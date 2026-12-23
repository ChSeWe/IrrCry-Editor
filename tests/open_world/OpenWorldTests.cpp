#include "jobs/FrameArena.h"
#include "jobs/JobSystem.h"
#include "streaming/WorldStreaming.h"
#include "streaming/WorldManifest.h"
#include "streaming/AsyncIoRing.h"
#include "streaming/PhysicsStreaming.h"
#include "streaming/OpenWorldRuntime.h"
#include "graphics/sort/RenderSort.h"
#include "graphics/sort/FrustumCulling.h"
#include "graphics/foliage/Foliage.h"
#include "runtime/AITickScheduler.h"
#include "assets_format/EAsset.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <span>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <mutex>
#include <thread>
using namespace irrcry;
int main(){
    {
        jobs::JobSystem jobsys(3); std::atomic<std::uint64_t> sum{0};
        jobsys.parallelFor(10000,37,[&](std::size_t b,std::size_t e){for(auto i=b;i<e;++i)sum.fetch_add(i,std::memory_order_relaxed);});
        assert(sum==49995000ull);
        jobs::JobGroup group; std::atomic<int> done{0};
        for(int i=0;i<64;++i)jobsys.submit(group,[&]{done.fetch_add(1,std::memory_order_relaxed);});
        jobsys.wait(group); assert(done==64);
    }
    {
        jobs::DoubleBufferedFrameArena arena(4096); auto& a=arena.beginFrame();
        auto* p=a.allocate(128,64); assert(reinterpret_cast<std::uintptr_t>(p)%64==0);
        assert(a.used()>=128); arena.beginFrame(); assert(arena.current().used()==0);
    }
    {
        streaming::WorldStreamingConfig cfg; cfg.cellSize=128;cfg.loadRadius=500;cfg.unloadRadius=700;cfg.lod0Distance=80;cfg.lod1Distance=180;cfg.lod2Distance=300;cfg.hysteresis=20;cfg.maxCachedCells=64;cfg.evaluationsPerFrame=13;
        streaming::WorldStreamer world(cfg);
        streaming::WorldCell near;near.coord={0,0};near.center={0,0,0};near.lods={{0,"near_lod0",1024,true},{1,"near_lod1",512,false},{2,"near_lod2",256,false},{3,"near_lod3",64,false}};assert(world.addCell(near));
        streaming::WorldCell far;far.coord={3,0};far.center={450,0,0};far.lods={{0,"far_lod0",1024,false},{1,"far_lod1",512,false},{2,"far_lod2",256,false},{3,"far_lod3",64,false}};far.hlodProxy="city_hlod";far.billboardAtlas="city_atlas";assert(world.addCell(far));
        auto plan=world.update({0,0,0},1,2);assert(plan.cellsEvaluated==2);assert(world.residency({0,0})->currentLod==0);assert(world.residency({3,0})->currentLod==4);
        bool nearLoad=false,collisionLoad=false,hlodLoad=false,atlasLoad=false;for(const auto&r:plan.load){nearLoad|=r.asset=="near_lod0"&&!r.collision;collisionLoad|=r.collision;hlodLoad|=r.asset=="city_hlod";atlasLoad|=r.asset=="city_atlas"&&r.kind==streaming::StreamResourceKind::BillboardAtlas;}
        assert(nearLoad&&collisionLoad&&hlodLoad&&atlasLoad);
        assert(world.residency({3,0})->billboardAtlasRequested);
        // HLOD proxy and atlas failures must be retried independently. A proxy failure
        // must not forget a successfully requested atlas, and vice versa.
        world.invalidateResidency({3,0}, streaming::StreamResourceKind::HlodProxy);
        const auto retryProxy = world.update({0,0,0}, 2, 2);
        bool proxyRetried = false, atlasDuplicated = false;
        for (const auto& request : retryProxy.load) {
            proxyRetried |= request.kind == streaming::StreamResourceKind::HlodProxy;
            atlasDuplicated |= request.kind == streaming::StreamResourceKind::BillboardAtlas;
        }
        assert(proxyRetried && !atlasDuplicated);
        world.invalidateResidency({3,0}, streaming::StreamResourceKind::BillboardAtlas);
        const auto retryAtlas = world.update({0,0,0}, 3, 2);
        bool atlasRetried = false, proxyDuplicated = false;
        for (const auto& request : retryAtlas.load) {
            atlasRetried |= request.kind == streaming::StreamResourceKind::BillboardAtlas;
            proxyDuplicated |= request.kind == streaming::StreamResourceKind::HlodProxy;
        }
        assert(atlasRetried && !proxyDuplicated);
        auto moved=world.update({350,0,0},4,2);bool collisionUnload=false,atlasUnload=false,proxyUnload=false;for(const auto&r:moved.unload){collisionUnload|=r.cell==(streaming::CellCoord{0,0})&&r.collision;atlasUnload|=r.asset=="city_atlas"&&r.kind==streaming::StreamResourceKind::BillboardAtlas;proxyUnload|=r.asset=="city_hlod"&&r.kind==streaming::StreamResourceKind::HlodProxy;}assert(collisionUnload&&atlasUnload&&proxyUnload);
        assert(!world.residency({3,0})->billboardAtlasRequested);
        streaming::TimeSlicedVisibility vis;std::vector<streaming::VisibilityCandidate> candidates;for(int i=0;i<100;++i)candidates.push_back({{i,0},{float(i*10),0,100},1});vis.setCandidates(std::move(candidates));std::size_t n=0;while(vis.pending())n+=vis.evaluate({0,0,0},100,1.5f,13).size();assert(n==100);
        streaming::WorldStreamer slice(cfg);for(int i=0;i<100;++i){streaming::WorldCell c;c.coord={i,1};c.center={float(i*128),0,0};c.lods={{3,"low",10,false}};slice.addCell(std::move(c));}std::size_t evaluated=0;for(int f=0;f<8;++f)evaluated+=slice.update({0,0,0},f,13).cellsEvaluated;assert(evaluated>=100);
        streaming::WorldStreamer fallback(cfg);streaming::WorldCell sparse;sparse.coord={0,0};sparse.lods={{3,"only_lod3",10,false}};assert(fallback.addCell(sparse));
        const auto fallbackFirst=fallback.update({0,0,0},1,1);assert(fallbackFirst.load.size()==1&&fallbackFirst.load.front().asset=="only_lod3");
        const auto fallbackNext=fallback.update({0,0,0},2,1);assert(fallbackNext.load.empty());
        assert(!fallback.addCell(sparse)); // Replacing resident metadata cannot orphan its backend resource.
        assert(!fallback.removeCell({0,0}));
    }
    {
        streaming::PhysicsChunkStreamer physics(128.0f, 1);
        const auto maxCoord = std::numeric_limits<std::int32_t>::max();
        const auto changes = physics.update({maxCoord, maxCoord});
        assert(!changes.empty() && physics.isActive({maxCoord, maxCoord}));
        assert(physics.activeCount() <= 4); // clamped neighbours collapse instead of overflowing.
        assert(physics.activeCount() == 4);
        const auto cleared = physics.clear();
        assert(cleared.size() == 4 && physics.activeCount() == 0);
        streaming::NavMeshTileStreamer nav(2);
        assert(nav.setTiles({{{maxCoord, maxCoord}, "edge.nav", 1}}));
        const auto navPlan = nav.update({maxCoord, maxCoord});
        assert(navPlan.load.size() == 1 && nav.isResident({maxCoord, maxCoord}));
    }
    {
        const std::string manifest = R"({
          "schemaVersion": 1,
          "cellSize": 128.0,
          "loadRadius": 512.0,
          "unloadRadius": 640.0,
          "lod0Distance": 64.0,
          "lod1Distance": 160.0,
          "lod2Distance": 320.0,
          "hysteresis": 16.0,
          "cacheLifetimeFrames": 90,
          "maxCachedCells": 32,
          "evaluationBudgetPerFrame": 8,
          "cells": [
            {"x":0,"z":0,"center":[0,0,0],"boundsRadius":8,"lods":[
              {"lod":0,"asset":"terrain/lod0.easset","estimatedBytes":2048,"collision":true},
              {"lod":3,"asset":"terrain/lod3.easset","estimatedBytes":128}
            ],"hlodProxy":"terrain/proxy.easset","billboardAtlas":"terrain/atlas.easset"}
          ],
          "navTiles": [{"x":0,"z":0,"asset":"nav/tile_0_0.easset","estimatedBytes":512}]
        })";
        streaming::WorldManifest parsed; std::string error;
        assert(streaming::parseWorldManifest(manifest, parsed, &error));
        assert(parsed.schemaVersion == 1 && parsed.cells.size() == 1 && parsed.navTiles.size() == 1);
        streaming::WorldStreamer configured(parsed.config);
        assert(configured.addCell(parsed.cells.front()));
        auto first = configured.update({0,0,0}, 1, 1);
        assert(!first.load.empty() && first.load.front().asset == "terrain/lod0.easset");
        streaming::NavMeshTileStreamer nav(0); assert(nav.setTiles(parsed.navTiles));
        assert(nav.update({0,0}).load.size() == 1);
        const auto oldVersion = parsed.schemaVersion;
        assert(!streaming::parseWorldManifest("{\"schemaVersion\":2}", parsed, &error));
        assert(parsed.schemaVersion == oldVersion && !error.empty());
        streaming::WorldManifest sample;
        const auto samplePath = std::filesystem::path(IRRCRY_SOURCE_DIR) / "tests/fixtures/open_world/world_cells.json";
        assert(streaming::loadWorldManifest(samplePath, sample, &error));
        assert(sample.cells.size() == 2 && sample.navTiles.size() == 2);
        assert(sample.config.cellSize == 128.0f && sample.config.evaluationsPerFrame == 128);
        assert(sample.config.lod0Distance == 80.0f && sample.config.lod1Distance == 220.0f && sample.config.lod2Distance == 480.0f);
    }
    {
        streaming::NavMeshTileStreamer nav(1);
        std::vector<streaming::NavMeshTile> tiles;
        for (int z = -2; z <= 2; ++z) for (int x = -2; x <= 2; ++x)
            tiles.push_back({{x,z}, "nav_" + std::to_string(x) + "_" + std::to_string(z), 4096});
        assert(nav.setTiles(tiles));
        auto first = nav.update({0,0});
        assert(first.load.size() == 9 && first.unload.empty() && nav.residentCount() == 9);
        auto moved = nav.update({1,0});
        assert(moved.load.size() == 3 && moved.unload.size() == 3 && nav.residentCount() == 9);
        assert(nav.isResident({1,0}) && !nav.isResident({-1,0}));
    }
    {
        streaming::PhysicsChunkStreamer physics(128,1);auto first=physics.update({0,0});assert(first.size()==9&&physics.activeCount()==9);auto next=physics.update({1,0});int adds=0,removes=0;for(auto c:next)(c.activate?adds:removes)++;assert(adds==3&&removes==3&&physics.activeCount()==9);
        streaming::FixedStepClock clock(1.0/60.0,3,0.25);auto r=clock.advance(1.0);assert(r.steps==3);assert(r.droppedSeconds>0.9&&r.droppedSeconds<1.0);
    }
    {
        streaming::PhysicsChunkStreamer physics(100.0f,0);
        assert((physics.worldToCell({-0.1f, 0.0f, -100.0f}) == streaming::CellCoord{-1,-1}));
        assert((physics.worldToCell({100.0f, 0.0f, 200.0f}) == streaming::CellCoord{1,2}));
        const auto active = physics.updateWorldPosition({-0.1f, 0.0f, -100.0f});
        assert(active.size() == 1 && physics.isActive({-1,-1}));
    }
    {
        const auto root = std::filesystem::temp_directory_path() / "irrcry_open_world_runtime_test";
        std::filesystem::remove_all(root); std::filesystem::create_directories(root / "terrain"); std::filesystem::create_directories(root / "nav");
        auto writeAsset = [](const std::filesystem::path& path, std::string guid, std::string payload) {
            assetfmt::Asset asset; asset.type = assetfmt::AssetType::Mesh; asset.guid = assetfmt::Guid(guid);
            assetfmt::Chunk chunk; chunk.id = assetfmt::ChunkData;
            const auto bytes = std::as_bytes(std::span(payload.data(), payload.size())); chunk.bytes.assign(bytes.begin(), bytes.end());
            asset.chunks.push_back(std::move(chunk)); std::string error; assert(assetfmt::writeEAsset(path, asset, &error));
        };
        writeAsset(root / "terrain" / "lod0.easset", "12345678-1234-4234-8234-123456789abc", std::string(100, 'T'));
        writeAsset(root / "nav" / "tile.easset", "22345678-1234-4234-8234-123456789abc", std::string(70, 'N'));

        std::size_t beginCount=0, finishCount=0, uploadedBytes=0, unloadCount=0, physicsChanges=0, physicsDeactivations=0;
        std::size_t collisionRegistrations=0, collisionUnregistrations=0, navRegistrations=0, navUnregistrations=0;
        std::size_t visibilityCount=0, foliageBatchCount=0, sortedCount=0, aiDispatchCount=0, physicsStepCalls=0, errors=0;
        std::vector<std::uint32_t> submittedIds;
        streaming::OpenWorldBackend backend;
        backend.beginAsset = [&](const streaming::StreamRequest&, const assetfmt::Asset&, std::string&) { ++beginCount; return true; };
        backend.uploadAssetChunk = [&](const streaming::StreamRequest&, const assetfmt::Asset&, std::size_t,
                                       std::size_t, std::span<const std::byte> bytes, std::string&) {
            uploadedBytes += bytes.size(); return true;
        };
        backend.finishAsset = [&](const streaming::StreamRequest&, const assetfmt::Asset&, std::string&) { ++finishCount; return true; };
        backend.registerCollisionAsset = [&](const streaming::StreamRequest&, const assetfmt::Asset&, std::string&) { ++collisionRegistrations; return true; };
        backend.unregisterCollisionAsset = [&](const streaming::StreamRequest&) { ++collisionUnregistrations; };
        backend.registerNavigationTile = [&](const streaming::StreamRequest&, const assetfmt::Asset&, std::string&) { ++navRegistrations; return true; };
        backend.unregisterNavigationTile = [&](const streaming::StreamRequest&) { ++navUnregistrations; };
        backend.unloadAsset = [&](const streaming::StreamRequest&) { ++unloadCount; };
        backend.setPhysicsCellActive = [&](streaming::CellCoord, bool active) { ++physicsChanges; if (!active) ++physicsDeactivations; };
        backend.stepPhysics = [&](double dt) { assert(dt > 0.0 && dt <= 1.0/60.0 + 1e-9); ++physicsStepCalls; };
        backend.dispatchAiTicks = [&](std::span<const std::uint64_t> ids) { aiDispatchCount += ids.size(); };
        backend.updateVisibility = [&](std::span<const streaming::VisibilityResult> result) { visibilityCount += result.size(); };
        backend.submitFoliageBatches = [&](std::span<const graphics::foliage::FoliageBatch> batches) { foliageBatchCount += batches.size(); };
        backend.collectRenderItems = [](std::vector<graphics::DrawItem>& items) { items = {{20,2,3},{10,1,3}}; };
        backend.submitSortedRenderItems = [&](std::span<const graphics::DrawItem> items) {
            ++sortedCount; if (items.size() >= 2) { submittedIds.clear(); for (const auto& item : items) submittedIds.push_back(item.objectId); }
        };
        backend.reportError = [&](const streaming::StreamRequest&, std::string_view) { ++errors; };

        streaming::OpenWorldRuntimeConfig config; config.assetRoot = root; config.ioCapacity = 8;
        config.maxIoCompletionsPerFrame = 8; config.maxRequestsPerFrame = 8; config.maxUploadTasksQueued = 2;
        config.uploadChunkBytes = 32; config.maxUploadBytesPerFrame = 64; config.maxUploadMillisecondsPerFrame = 2.0;
        config.navTileRadius = 0; config.physicsCellSize = 100.0f; config.physicsNeighbourRadius = 0;
        config.visibilityEvaluationsPerFrame = 1;
        streaming::OpenWorldRuntime runtime(config, backend);
        assert(runtime.jobs().workerCount() >= 1);
        assert(runtime.frameArena().capacity() >= 64);
        streaming::WorldCell cell; cell.coord={0,0}; cell.center={0,0,0}; cell.boundsRadius=10;
        cell.lods={{0,"terrain/lod0.easset",100,true}};
        // Install the world and navigation tile registries transactionally.
        streaming::WorldManifest valid; valid.schemaVersion=1; valid.config.cellSize=100; valid.config.loadRadius=300;
        valid.config.unloadRadius=400; valid.config.lod0Distance=60; valid.config.lod1Distance=120;
        valid.config.lod2Distance=180; valid.config.evaluationsPerFrame=8;
        valid.cells.push_back(cell); valid.navTiles.push_back({{0,0},"nav/tile.easset",70});
        std::string error; assert(runtime.setManifest(std::move(valid), &error));
        runtime.foliage().upsert({{0,0},{0,0,0},"trees.atlas",20,10,42});
        runtime.aiScheduler().upsert(9001, {0,0,0});
        std::size_t totalFinished=0;
        for (std::uint64_t frame=1; frame<300 && totalFinished<3; ++frame) {
            const auto stats = runtime.tick({{0,0,0},{0,0},frame,1.0/60.0,8});
            totalFinished += stats.assetsFinished;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        assert(totalFinished == 3); // visual LOD, collision asset and nav tile
        assert(beginCount == 3 && finishCount == 3 && uploadedBytes == 270);
        assert(runtime.residentResources() == 3 && runtime.pendingIo() == 0);
        assert(collisionRegistrations == 1 && navRegistrations == 1);
        assert(physicsChanges == 1 && runtime.foliage().buildBatches({0,0,0}).size() == 1);
        assert(aiDispatchCount >= 1);
        assert(physicsStepCalls >= 1);
        assert(visibilityCount >= 1 && foliageBatchCount >= 1 && sortedCount >= 1);
        assert(submittedIds.size() == 2 && submittedIds[0] == 1 && submittedIds[1] == 2);
        assert(errors == 0);
        // Replacing a running world releases all resident resources and physics cells,
        // and drops project-specific AI/foliage indexes before the next manifest begins.
        streaming::WorldManifest replacement; replacement.schemaVersion = 1;
        replacement.config.cellSize = 100.0f; replacement.config.loadRadius = 300.0f;
        replacement.config.unloadRadius = 400.0f;
        assert(runtime.setManifest(std::move(replacement), &error));
        assert(runtime.residentResources() == 0 && runtime.aiScheduler().size() == 0);
        assert(runtime.foliage().buildBatches({0,0,0}).empty());
        assert(unloadCount == 3 && physicsDeactivations == 1);
        runtime.shutdown(); assert(unloadCount == 3);
        assert(collisionUnregistrations == 1 && navUnregistrations == 1);
        std::filesystem::remove_all(root);
    }
    {
        runtime::AITickConfig cfg;cfg.nearDistance=35;cfg.mediumDistance=120;cfg.farDistance=320;runtime::AITickScheduler ai(cfg);
        for(std::uint64_t i=0;i<200;++i){const float d=i<50?10.0f:(i<120?80.0f:(i<180?250.0f:500.0f));ai.upsert(i,{d,0,0});}
        for(std::uint64_t i=200;i<1200;++i) ai.upsert(i,{10000.0f+static_cast<float>(i),0,10000.0f});
        const auto due=ai.collectDue({0,0,0},1);assert(ai.size()==1200);assert(ai.find(1)->lod==runtime::AITickLod::Near);assert(ai.find(60)->lod==runtime::AITickLod::Medium);assert(ai.find(140)->lod==runtime::AITickLod::Far);assert(ai.find(190)->lod==runtime::AITickLod::Dormant);assert(ai.find(1000)->lod==runtime::AITickLod::Dormant);assert(ai.activeCandidateCount()<200);assert(due.size()<=200);
        bool mediumDue=false;for(std::uint64_t f=2;f<8;++f){for(auto id:ai.collectDue({0,0,0},f))if(id==60)mediumDue=true;}assert(mediumDue);
    }
    {
        using namespace graphics;
        RenderItemKey near{RenderPass::Opaque,1,1,1,0.1f},far{RenderPass::Opaque,1,1,1,0.9f};
        assert(makeRenderSortKey(near)<makeRenderSortKey(far));
        RenderItemKey transparentNear{RenderPass::Transparent,1,1,1,0.1f},transparentFar{RenderPass::Transparent,1,2,2,0.9f};
        assert(makeRenderSortKey(transparentFar)<makeRenderSortKey(transparentNear));
        std::vector<DrawItem> drawItems{
            {makeRenderSortKey({RenderPass::Opaque,2,4,7,0.8f}),10,6},
            {makeRenderSortKey({RenderPass::Opaque,2,4,7,0.2f}),11,12},
            {makeRenderSortKey({RenderPass::Opaque,3,4,7,0.1f}),12,3},
            {makeRenderSortKey({RenderPass::Transparent,2,4,7,0.2f}),13,6},
            {makeRenderSortKey({RenderPass::Transparent,3,4,7,0.9f}),14,9}
        };
        sortDrawItems(drawItems);
        assert(drawItems[0].objectId==11 && drawItems[1].objectId==10);
        assert(drawItems[3].objectId==14 && drawItems[4].objectId==13);
        const auto batches=buildDrawBatches(drawItems);
        assert(batches.size()==4);
        assert(batches[0].pass==RenderPass::Opaque && batches[0].itemCount==2 && batches[0].totalIndices==18);
        assert(batches[2].pass==RenderPass::Transparent && batches[2].itemCount==1);
        assert(batches[3].pass==RenderPass::Transparent && batches[3].itemCount==1);
        assert(passesSmallFeatureCull(2.0f,1.5f));assert(!passesSmallFeatureCull(0.5f,1.5f));
        const std::vector<float> cx{0.0f,20.0f},cy{0.0f,0.0f},cz{0.0f,0.0f},cr{1.0f,1.0f};
        const std::vector<FrustumPlane> planes{{1,0,0,0},{-1,0,0,10}};std::vector<std::uint8_t> visible(2);
        cullSpheres(cx,cy,cz,cr,planes,visible);assert(visible[0]==1&&visible[1]==0);
        using namespace graphics::foliage;std::vector<GrassTuft> tufts(20);auto patch=buildGrassPatch(1,{0,0},tufts,2);assert(patch.vertices.size()==16&&patch.indices.size()==24&&patch.alphaClip);
        FoliageManager fm;FoliageCell local{{0,0},{0,0,0},"tree_atlas",100,40,1};local.atlasUvRect={0.25f,0.125f,0.75f,0.875f};fm.upsert(local);
        for (std::int32_t z=100;z<140;++z) for (std::int32_t x=100;x<140;++x)
            fm.upsert({{x,z},{static_cast<float>(x)*128.0f,0,static_cast<float>(z)*128.0f},"far_atlas",20,10,2});
        auto b1=fm.buildBatches({0,0,0});assert(b1.size()==1&&b1[0].representation==FoliageRepresentation::MeshPatch);
        auto b2=fm.buildBatches({500,0,0});assert(b2.size()==1&&b2[0].representation==FoliageRepresentation::CrossImposter);
        assert(b2[0].atlasUvRect[0]==0.25f&&b2[0].atlasUvRect[1]==0.125f&&b2[0].atlasUvRect[2]==0.75f&&b2[0].atlasUvRect[3]==0.875f);
    }
    {
        const auto dir=std::filesystem::temp_directory_path()/"irrcry_rev7_io_test";std::filesystem::create_directories(dir);const auto file=dir/"test.bin";{std::ofstream f(file,std::ios::binary);f<<"open-world-stream";}
        streaming::AsyncIoRing io(4);bool finished=false;std::size_t bytes=0;assert(io.request(file,[&](streaming::IoResult&& r){assert(r.error.empty());bytes=r.bytes.size();finished=true;}));
        for (const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10); !finished && std::chrono::steady_clock::now() < deadline;) { io.pollCompleted(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        assert(finished&&bytes==17);io.shutdown();
        // EPAK entry read + EAsset chunk decompression happens on the I/O worker.
        assetfmt::Asset asset;asset.type=assetfmt::AssetType::Mesh;asset.guid=assetfmt::Guid("12345678-1234-4234-8234-123456789abc");
        assetfmt::Chunk chunk;chunk.id=assetfmt::ChunkData;const std::string payload="compressed-world-chunk";auto span=std::as_bytes(std::span(payload.data(),payload.size()));chunk.bytes.assign(span.begin(),span.end());
        if(assetfmt::supportsCompression(assetfmt::Compression::LZ4)) { chunk.compression=assetfmt::Compression::LZ4; }
        asset.chunks.push_back(std::move(chunk));
        const auto assetPath=dir/"chunk.easset";std::string error;assert(assetfmt::writeEAsset(assetPath,asset,&error));std::ifstream af(assetPath,std::ios::binary);std::string encoded((std::istreambuf_iterator<char>(af)),{});std::vector<std::byte> packed(encoded.size());std::memcpy(packed.data(),encoded.data(),encoded.size());
        assetfmt::EpakSource source{asset.guid,"assets/chunk.easset",std::move(packed),0};const auto pakPath=dir/"world.epak";assert(assetfmt::writeEpak(pakPath,std::span<const assetfmt::EpakSource>(&source,1),&error));assetfmt::Epak pak;assert(assetfmt::readEpak(pakPath,pak,&error));
        streaming::AsyncIoRing pakIo(2);bool pakFinished=false;assert(pakIo.requestEpakAsset(pak,pak.entries.front(),[&](streaming::IoResult&& r){assert(r.error.empty()&&r.decodedAsset.has_value());assert(!r.decodedAsset->chunks.empty());assert(r.decodedAsset->chunks.front().bytes.size()==payload.size());pakFinished=true;}));
        for (const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10); !pakFinished && std::chrono::steady_clock::now() < deadline;) { pakIo.pollCompleted(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }assert(pakFinished);pakIo.shutdown();
        streaming::UploadBudget budget({1024,2.0});std::size_t uploads=0;budget.enqueue(1500,[&]{++uploads;});auto s=budget.processFrame();assert(uploads==0&&s.deferred&&budget.queued()==1);streaming::UploadBudget smaller({1024,2.0});smaller.enqueue(512,[&]{++uploads;});smaller.enqueue(512,[&]{++uploads;});auto u=smaller.processFrame();assert(uploads==2&&u.uploadedBytes==1024&&!u.deferred);
        std::error_code ec;std::filesystem::remove_all(dir,ec);
    }
    std::cout<<"Open-world tests passed\n";return 0;
}
