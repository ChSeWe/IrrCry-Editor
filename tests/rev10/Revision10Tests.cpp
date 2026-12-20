#include "streaming/cssp/ChronoStrideScheduler.h"
#include "streaming/cssp/CsspEntitySync.h"
#include "streaming/OpenWorldRuntime.h"
#include "graphics/lighting/InstantRadianceCache.h"
#include "shader_lang/tiers/TierVariantCompiler.h"
#include "shader_lang/tiers/WarmupManifest.h"
#include "shader_lang/tiers/ShaderWarmupService.h"
#include "project/ProjectFile.h"
#include "project/journal/DeltaPayload.h"
#include "graphics/upscaling/TemporalUpscaler.h"
#include "graphics/upscaling/ZcrSfpPipeline.h"
#include "graphics/upscaling/AdaptiveCppRuntimeConfig.h"
#include "graphics/upscaling/AdaptiveCppKernelRuntime.h"

#include <cassert>
#include <algorithm>
#include <unordered_set>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs=std::filesystem;
using namespace irrcry;

namespace {
struct FakeGl {
    static inline std::uint32_t next{1};
    static void gen(int count,std::uint32_t* ids){for(int i=0;i<count;++i)ids[i]=next++;}
    static void bind(std::uint32_t,std::uint32_t){}
    static void data(std::uint32_t,std::ptrdiff_t,const void*,std::uint32_t){}
    static void del(int,const std::uint32_t*){}
};
struct FakeSyclAdapter final : graphics::upscaling::IGlSyclKernelInteropAdapter {
    bool registerGlBuffer(unsigned,std::uint32_t,std::size_t,std::string*) override{return true;}
    void unregisterGlBuffer(unsigned) noexcept override{}
    bool acquire(unsigned,std::uint64_t fence,std::uint64_t& event) override{if(!fence)return false;event=++next;return true;}
    bool release(unsigned,std::uint64_t& event) override{event=++next;readyEvents.insert(event);return true;}
    bool ready(std::uint64_t event) override{return readyEvents.contains(event);}
    void cancel(unsigned) noexcept override{}
    bool enqueueTemporalUpscale(unsigned,const graphics::upscaling::TemporalDispatchParams&,std::string*) override{++dispatches;return true;}
    void waitForIdle() noexcept override{}
    std::uint64_t next{};unsigned dispatches{};std::unordered_set<std::uint64_t> readyEvents;
};
}

int main(){
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    {
        streaming::cssp::ChronoStrideScheduler scheduler;
        for(std::uint64_t id=1;id<=500;++id){
            streaming::cssp::EntityDesc e; e.id=id;e.position={1000.0f+static_cast<float>(id),0.0f,0.0f};
            assert(scheduler.upsert(e,{0,0,0},0));
            const auto* state=scheduler.find(id);assert(state&&state->stride==8);
        }
        std::size_t total=0;
        for(std::uint64_t frame=0;frame<8;++frame){auto due=scheduler.collectDue(frame);total+=due.size();}
        assert(total==500);
        assert(scheduler.promote(25,9,"collision contact"));
        auto promoted=scheduler.collectDue(9);assert(std::find(promoted.begin(),promoted.end(),25)!=promoted.end());
        auto events=scheduler.consumePromotions();assert(events.size()==1&&events[0].entityId==25);
        const auto sector=scheduler.sectorFor({-1.0f,65.0f,129.0f});assert(sector.x==-1&&sector.y==1&&sector.z==2);

        // --- Rev. 10 gameplay/ECS integration: register/update/remove via CsspEntitySync ---
        {
            streaming::cssp::ChronoStrideScheduler ecsScheduler;
            streaming::cssp::CsspEntitySync sync(ecsScheduler);
            std::vector<streaming::cssp::GameplayEntityState> world;
            world.reserve(200);
            for(std::uint64_t id=1;id<=200;++id){
                streaming::cssp::GameplayEntityState state;
                state.id=id;
                // Beyond the default farDistance: non-moving, non-critical entities sit at stride 8.
                state.position={5000.0f+static_cast<float>(id)*10.0f,0.0f,0.0f};
                state.traits.moving=(id%5==0);
                world.push_back(state);
            }
            world[0].traits.player=true;
            world[0].position={0.0f,0.0f,0.0f};
            auto r0=sync.frameSync(world,{0,0,0},0);
            assert(r0.registered==200&&r0.removed==0&&sync.trackedCount()==200);
            // The player and every moving entity run at stride 1 and are due on frame 0;
            // far ambient entities are due only when their phase-ring slot matches.
            std::size_t expectedDue=0;
            for(std::uint64_t id=1;id<=200;++id){
                const auto* sched=ecsScheduler.find(id);
                assert(sched);
                if(sched->stride==1) ++expectedDue;
                else if(sched->slot==0) ++expectedDue; // stride 2/4/8 phase bucket 0 on frame 0
            }
            assert(r0.due.size()==expectedDue&&expectedDue>=41);
            assert(std::find(r0.due.begin(),r0.due.end(),1)!=r0.due.end());
            for(std::uint64_t id=5;id<=200;id+=5)
                assert(std::find(r0.due.begin(),r0.due.end(),id)!=r0.due.end());
            assert(std::find(r0.due.begin(),r0.due.end(),200)!=r0.due.end());
            // An unchanged ECS snapshot registers, updates and removes nothing.
            auto r1=sync.frameSync(world,{0,0,0},1);
            assert(r1.registered==0&&r1.updated==0&&r1.removed==0);
            // Moving an entity refreshes its schedule without re-registration.
            world[7].position={6000.0f,64.0f,0.0f};
            auto r2=sync.frameSync(world,{0,0,0},2);
            assert(r2.updated==1&&r2.registered==0&&r2.removed==0);
            // Entities missing from the ECS snapshot leave the scheduler entirely.
            world.resize(100);
            auto r3=sync.frameSync(world,{0,0,0},3);
            assert(r3.removed==100&&sync.trackedCount()==100&&ecsScheduler.size()==100);
            // A critical contact promotes a far ambient entity to stride 1 immediately.
            assert(sync.promoteForContact(91,4,"physics contact"));
            auto due4=ecsScheduler.collectDue(4);
            assert(std::find(due4.begin(),due4.end(),91)!=due4.end());
            auto ecsEvents=ecsScheduler.consumePromotions();
            assert(ecsEvents.size()==1&&ecsEvents[0].entityId==91&&ecsEvents[0].reason=="physics contact");
            // Unregistered ids cannot be promoted; ids already at stride 1 are not re-promoted.
            assert(!sync.promoteForContact(9999,4,"unknown"));
            assert(!sync.promoteForContact(90,4,"already stride 1")); // 90 % 5 == 0 → moving

            // End-to-end: gameplay registers into the runtime-owned scheduler and the
            // OpenWorldRuntime backend receives the due gameplay ticks and the promotion.
            streaming::OpenWorldRuntime runtime;
            streaming::OpenWorldBackend backend;
            std::vector<std::uint64_t> dispatched;
            std::size_t stridePromotions=0;
            backend.dispatchCsspTicks=[&](std::span<const std::uint64_t> due){dispatched.insert(dispatched.end(),due.begin(),due.end());};
            backend.stridePromoted=[&](const streaming::cssp::PromotionEvent&){++stridePromotions;};
            runtime.setBackend(backend);
            streaming::WorldManifest manifest; // schemaVersion 1; CSSP dispatch needs no cells
            std::string manifestError;
            assert(runtime.setManifest(std::move(manifest),&manifestError));
            streaming::cssp::CsspEntitySync runtimeSync(runtime.csspScheduler());
            std::vector<streaming::cssp::GameplayEntityState> gameplay;
            gameplay.push_back({7,{0.0f,0.0f,0.0f},{true,false,false,true}});       // player
            gameplay.push_back({8,{0.0f,0.0f,0.0f},{false,true,true,true}});         // critical physics
            gameplay.push_back({9,{8000.0f,0.0f,8000.0f},{false,false,false,true}}); // far ambient
            (void)runtimeSync.frameSync(gameplay,{0,0,0},0);
            assert(runtimeSync.promoteForContact(9,0,"collision contact"));
            streaming::OpenWorldFrameInput input;
            input.camera={0.0f,0.0f,0.0f};
            input.playerCell={0,0};
            input.frameIndex=0;
            input.deltaSeconds=1.0f/60.0f;
            const auto stats=runtime.tick(input);
            assert(stats.csspTicks==3&&dispatched.size()==3);
            assert(stats.csspPromotions==1&&stridePromotions==1);
            runtime.shutdown();
        }
    }
#endif
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
    {
        graphics::lighting::InstantRadianceCache cache({2.0f,3,8,0.5f});
        cache.update({0.5f,0.5f,0.5f},{2.0f,1.0f,0.5f},10);
        graphics::lighting::Radiance r{};assert(cache.sample({0.2f,0.2f,0.2f},12,r));
        assert(std::abs(r.r-2.0f)<0.01f);assert(!cache.sample({0.2f,0.2f,0.2f},14,r));
        assert(cache.stats().hits==1&&cache.stats().misses==1);
    }
#endif
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    {
        const std::string source=R"(shader_type spatial;
uniform bool use_normal_map : tier_static = true;
uniform bool use_parallax : tier_static = false;
void fragment(){ if(use_normal_map){ ALBEDO=vec3(1.0); } if(use_parallax){ ROUGHNESS=0.2; } }
)";
        shader::tiers::TierVariantCompiler compiler;auto variants=compiler.compileAll(source,shader::Target::KeplerGL33);
        assert(variants.size()==3&&variants[0].shader.success&&variants[1].shader.success&&variants[2].shader.success);
        assert(variants[0].hash!=variants[2].hash);
        assert(variants[0].shader.fragmentSource.find("#define use_normal_map 0")!=std::string::npos);
        assert(variants[2].shader.fragmentSource.find("#define use_parallax 1")!=std::string::npos);
        assert(variants[2].shader.fragmentSource.find("uniform bool use_parallax") == std::string::npos);
        assert(shader::tiers::TierVariantCompiler::selectTier({32.0f,400.0f,shader::tiers::Tier::High})==shader::tiers::Tier::Low);
        assert(shader::tiers::TierVariantCompiler::selectTier({4096.0f,10.0f,shader::tiers::Tier::High,4.0f})==shader::tiers::Tier::Low);
        shader::tiers::WarmupManifest manifest;std::string error;
        for(const auto&v:variants)assert(manifest.add({"zone/shaders/terrain.eshader",v.tier,v.hash},&error));
        shader::tiers::WarmupManifest decoded;assert(decoded.parse(manifest.serialize(),&error));
        assert(decoded.forAsset("zone/shaders/terrain.eshader").size()==3);

        // --- Shader warmup driver cache: compile, reuse, driver/source/blob invalidation ---
        const auto warmDir=fs::temp_directory_path()/"irrcry_rev10_warmup_tests";fs::remove_all(warmDir);fs::create_directories(warmDir);
        {
            shader::tiers::ShaderWarmupService warmup(compiler,warmDir);
            auto loader=[&](const std::string&,std::string&)->std::optional<std::string>{return source;};
            const shader::tiers::DriverFingerprint driver{"TestGL","1.0"};
            auto stats=warmup.warmup(manifest,shader::Target::KeplerGL33,driver,loader,&error);
            assert(stats.entries==3&&stats.compiled==3&&stats.reused==0&&stats.failed==0&&error.empty());
            assert(warmup.cachedCount()==3);
            const auto high=warmup.lookup("zone/shaders/terrain.eshader",shader::tiers::Tier::High);
            assert(high&&high->variantHash==variants[2].hash&&!high->vertexSource.empty()&&!high->fragmentSource.empty());
            // Unchanged sources warm entirely from the cache without recompiling.
            stats=warmup.warmup(manifest,shader::Target::KeplerGL33,driver,loader,&error);
            assert(stats.compiled==0&&stats.reused==3&&stats.failed==0);
            // A different GL driver generation must rebuild, not reuse, the cache.
            stats=warmup.warmup(manifest,shader::Target::KeplerGL33,shader::tiers::DriverFingerprint{"OtherGL","9.9"},loader,&error);
            assert(stats.compiled==3&&stats.reused==0);
            // A changed asset source invalidates its tiers even against a stale manifest hash.
            const std::string changedSource=source+"\n// touched";
            auto changedLoader=[&](const std::string&,std::string&)->std::optional<std::string>{return changedSource;};
            stats=warmup.warmup(manifest,shader::Target::KeplerGL33,driver,changedLoader,&error);
            assert(stats.compiled==3&&stats.reused==0);
            stats=warmup.warmup(manifest,shader::Target::KeplerGL33,driver,changedLoader,&error);
            assert(stats.compiled==0&&stats.reused==3);
            // Torn cache blobs are recompiled instead of being served to the driver.
            for(const auto& entry:fs::directory_iterator(warmDir))
                if(entry.path().extension()==".warmup"){std::ofstream f(entry.path(),std::ios::binary|std::ios::trunc);f<<"garbage";}
            stats=warmup.warmup(manifest,shader::Target::KeplerGL33,driver,changedLoader,&error);
            assert(stats.compiled==3&&stats.reused==0);
            // warmupAll registers deterministic manifest entries and reports loader failures.
            shader::tiers::WarmupManifest autoManifest;
            stats=warmup.warmupAll({"a.eshader","b.eshader"},shader::Target::KeplerGL33,driver,loader,&autoManifest,&error);
            assert(stats.entries==6&&stats.compiled==6&&stats.reused==0&&stats.failed==0);
            assert(autoManifest.forAsset("a.eshader").size()==3&&autoManifest.forAsset("b.eshader").size()==3);
            auto failingLoader=[&](const std::string&,std::string&e)->std::optional<std::string>{e="missing";return std::nullopt;};
            stats=warmup.warmupAll({"a.eshader","b.eshader"},shader::Target::KeplerGL33,driver,failingLoader,nullptr,&error);
            // Unavailable sources are counted once per asset; no manifest entries are fabricated for them.
            assert(stats.failed==2&&!stats.firstError.empty());
        }
        fs::remove_all(warmDir);
    }
#endif
#if IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL
    {
        const auto dir=fs::temp_directory_path()/"irrcry_rev10_journal_tests";fs::remove_all(dir);fs::create_directories(dir);
        project::journal::DeltaJournal journal(dir/"world.journal");project::journal::DeltaRecord d;d.entityId=42;d.kind=project::journal::DeltaKind::Transform;d.key="localTransform";d.payload={std::byte{1},std::byte{2}};
        std::uint64_t seq{};std::string error;assert(journal.append(d,&seq,&error)&&seq==1);
        auto replay=journal.replay();assert(replay.records.size()==1&&replay.records[0].entityId==42&&!replay.ignoredCorruptTail);
        project::journal::Snapshot snap;snap.lastSequence=1;snap.records=replay.records;assert(project::journal::BinarySnapshot::writeAtomic(dir/"world.snapshot",snap,&error));
        project::journal::Snapshot loaded;assert(project::journal::BinarySnapshot::read(dir/"world.snapshot",loaded,&error));assert(loaded.lastSequence==1&&loaded.records.size()==1);
        project::ProjectStore store(dir/"game.eproj");project::journal::DeltaRecord d1;d1.entityId=42;d1.kind=project::journal::DeltaKind::Transform;d1.key="localTransform";d1.payload={std::byte{1},std::byte{2}};assert(store.appendDelta(d1,&seq,&error)&&seq==1);project::journal::DeltaRecord d2;d2.entityId=42;d2.kind=project::journal::DeltaKind::Property;d2.key="health";d2.payload={std::byte{99}};assert(store.appendDelta(d2,&seq,&error)&&seq==2);
        project::journal::Snapshot recovered;assert(store.recoverDeltas(recovered,&error));assert(recovered.lastSequence==2&&recovered.records.size()==2);
        assert(store.compactDeltas(recovered,&error));assert(store.appendDelta(d2,&seq,&error)&&seq==3);

        // --- Editor delta payloads: round-trips and the append/recover last-wins semantics ---
        {
            core::Transform tf;tf.position={1.5f,-2.25f,3.75f};tf.rotationEulerDeg={10.0f,20.5f,30.25f};tf.scale={2.0f,0.5f,1.25f};
            auto tfBytes=project::journal::serializeTransform(tf);
            auto parsed=project::journal::parseTransform(tfBytes);
            assert(parsed&&parsed->position==tf.position&&parsed->rotationEulerDeg==tf.rotationEulerDeg&&parsed->scale==tf.scale);
            assert(!project::journal::parseTransform({}));
            assert(project::journal::parseEntityName(project::journal::serializeEntityName("Guard Tower #3"))=="Guard Tower #3");
            assert(project::journal::parseEntityVisible(project::journal::serializeEntityVisible(false))==false);
            assert(project::journal::parseLayerChange(project::journal::serializeLayerChange(7))==7);
            project::journal::EntitySnapshot snapshot;
            snapshot.entityId=99;snapshot.kind=7;snapshot.name="Spawn Point";snapshot.layerId=3;
            snapshot.visible=false;snapshot.assetPath="assets/spawn.easset";snapshot.groupName="Gameplay";
            auto snapBytes=project::journal::serializeEntitySnapshot(snapshot);
            auto parsedSnapshot=project::journal::parseEntitySnapshot(snapBytes);
            assert(parsedSnapshot&&parsedSnapshot->entityId==99&&parsedSnapshot->kind==7&&parsedSnapshot->name=="Spawn Point"
                   &&parsedSnapshot->layerId==3&&!parsedSnapshot->visible&&parsedSnapshot->assetPath=="assets/spawn.easset"
                   &&parsedSnapshot->groupName=="Gameplay"&&parsedSnapshot->transform==core::Transform{});

            // Editor mutation sites journal through make*Record(); recovery keeps the last
            // record per (entity, kind, key) and DeleteEntity drops the entity entirely.
            project::ProjectStore editStore(dir/"scene.eproj");
            assert(editStore.appendDelta(project::journal::makeEntityCreateRecord(snapshot),&seq,&error));
            core::Transform moved;moved.position={9.0f,8.0f,7.0f};
            assert(editStore.appendDelta(project::journal::makeTransformRecord(99,moved),&seq,&error));
            assert(editStore.appendDelta(project::journal::makeTransformRecord(99,tf),&seq,&error)); // second edit wins
            assert(editStore.appendDelta(project::journal::makeNameRecord(99,"Tower"),&seq,&error));
            assert(editStore.appendDelta(project::journal::makeVisibleRecord(99,false),&seq,&error));
            assert(editStore.appendDelta(project::journal::makeLayerRecord(99,3),&seq,&error));
            project::journal::Snapshot editRecovered;
            assert(editStore.recoverDeltas(editRecovered,&error)&&editRecovered.records.size()==5);
            const auto findRecord=[&](project::journal::DeltaKind kind,std::string_view key){
                for(const auto& r:editRecovered.records)if(r.kind==kind&&r.key==key)return &r;
                return static_cast<const project::journal::DeltaRecord*>(nullptr);};
            const auto* transformRecord=findRecord(project::journal::DeltaKind::Transform,"transform");
            assert(transformRecord);
            const auto lastTransform=project::journal::parseTransform(transformRecord->payload);
            assert(lastTransform&&lastTransform->position==tf.position);
            assert(editStore.appendDelta(project::journal::makeEntityDeleteRecord(99),&seq,&error));
            project::journal::Snapshot afterDelete;
            assert(editStore.recoverDeltas(afterDelete,&error)&&afterDelete.records.empty());
        }
        fs::remove_all(dir);
    }
#endif
    {
        graphics::upscaling::CpuTemporalUpscaler upscaler;
        graphics::upscaling::FrameInputs input;input.color.width=2;input.color.height=2;input.outputWidth=4;input.outputHeight=4;input.color.rgba.assign(16,0.5f);input.reactive.assign(4,0.0f);
        auto first=upscaler.process(input);assert(first.valid()&&first.width==4&&first.height==4);
        input.reactive.assign(4,1.0f);auto second=upscaler.process(input);assert(second.valid());upscaler.reset();
    }
    {
        using namespace graphics::upscaling;
        FakeSyclAdapter adapter;std::vector<std::uint64_t> presented;unsigned fallbacks=0;
        ZcrSfpCallbacks cb;cb.presentUpscaled=[&](std::uint32_t,std::uint64_t f){presented.push_back(f);};cb.presentOpenGlFallback=[&](std::uint64_t){++fallbacks;};
        OpenGlBufferApi gl{FakeGl::gen,FakeGl::bind,FakeGl::data,FakeGl::del};
        ZcrSfpPipeline pipeline(gl,adapter,cb);std::string error;assert(pipeline.initialize(4096,&error));
        TemporalDispatchParams p;p.width=16;p.height=16;
        assert(pipeline.processFrame(0,100,p).computeSubmitted);assert(pipeline.processFrame(1,101,p).computeSubmitted);
        auto frame2=pipeline.processFrame(2,102,p);assert(frame2.upscaledDisplayed&&frame2.computeSubmitted&&presented.size()==1&&presented[0]==0);
        pipeline.shutdown();
        assert(configureAdaptiveCppRuntime({AdaptiveCppSubmissionMode::LowLatencyDirect,true},&error));
        const char* scheduler=std::getenv("ACPP_RT_SCHEDULER");assert(scheduler&&std::string(scheduler)=="direct");
        AdaptiveCppKernelRuntime runtime;std::string loadError;
        assert(!runtime.load(fs::temp_directory_path()/"missing-irrcry-acpp-kernel.so",{},&loadError));
        assert(!runtime.loaded()&&!loadError.empty());
    }
    return 0;
}
