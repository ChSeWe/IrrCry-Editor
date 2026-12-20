#include "physics/TransformHierarchy.h"
#include "animation/sprite/AnimatedSprite.h"
#include "material/animated/AnimatedMaterial.h"
#include "graphics/upscaling/TemporalUpscaler.h"
#include "graphics/upscaling/GlPboInterop.h"
#include "graphics/upscaling/CudaSm30NrBackend.h"
#include "engine/Scene2DService.h"
#include "scene2d/SpriteAtlas.h"
#if IRCRY_TEST_HAS_VIRTUAL_GEOMETRY
#include "graphics/vgeom/VirtualGeometry.h"
#include "graphics/vgeom/MeshSimplifier.h"
#include "graphics/vgeom/VisibilityBufferRenderer.h"
#endif

#include <cassert>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unordered_set>
#include <iostream>
#include <unordered_map>

using namespace irrcry;

#if IRCRY_TEST_HAS_VIRTUAL_GEOMETRY
namespace {
struct VisibilityFakeGlState { std::uint32_t next{1}; std::uint32_t dispatches{}, multiDraws{}, drawArrays{}; std::uint32_t lastDrawCount{}; std::vector<std::pair<std::uint32_t,std::uint32_t>> storageBindings; } gVisibilityFakeGl;
void visFakeGenBuffers(graphics::vgeom::GlSize n,graphics::vgeom::GlUInt* ids){for(int i=0;i<n;++i)ids[i]=gVisibilityFakeGl.next++;}
void visFakeDeleteBuffers(graphics::vgeom::GlSize,const graphics::vgeom::GlUInt*){}
void visFakeBindBuffer(graphics::vgeom::GlEnum,graphics::vgeom::GlUInt){}
void visFakeBufferData(graphics::vgeom::GlEnum,graphics::vgeom::GlSizePtr,const void*,graphics::vgeom::GlEnum){}
void visFakeBindBufferBase(graphics::vgeom::GlEnum target,graphics::vgeom::GlUInt index,graphics::vgeom::GlUInt buffer){if(target==0x90D2u)gVisibilityFakeGl.storageBindings.emplace_back(index,buffer);}
void visFakeGenVertexArrays(graphics::vgeom::GlSize n,graphics::vgeom::GlUInt* ids){for(int i=0;i<n;++i)ids[i]=gVisibilityFakeGl.next++;}
void visFakeDeleteVertexArrays(graphics::vgeom::GlSize,const graphics::vgeom::GlUInt*){}
void visFakeBindVertexArray(graphics::vgeom::GlUInt){}
void visFakeEnableAttrib(graphics::vgeom::GlUInt){}
void visFakeVertexAttrib(graphics::vgeom::GlUInt,graphics::vgeom::GlInt,graphics::vgeom::GlEnum,graphics::vgeom::GlBoolean,graphics::vgeom::GlSize,const void*){}
void visFakeVertexAttribI(graphics::vgeom::GlUInt,graphics::vgeom::GlInt,graphics::vgeom::GlEnum,graphics::vgeom::GlSize,const void*){}
void visFakeUseProgram(graphics::vgeom::GlUInt){}
graphics::vgeom::GlInt visFakeGetUniform(graphics::vgeom::GlUInt,const char*){return 0;}
void visFakeUniform1i(graphics::vgeom::GlInt,graphics::vgeom::GlInt){}
void visFakeUniform1ui(graphics::vgeom::GlInt,graphics::vgeom::GlUInt){}
void visFakeUniform1f(graphics::vgeom::GlInt,float){}
void visFakeUniform2i(graphics::vgeom::GlInt,graphics::vgeom::GlInt,graphics::vgeom::GlInt){}
void visFakeUniform3f(graphics::vgeom::GlInt,float,float,float){}
void visFakeUniform4fv(graphics::vgeom::GlInt,graphics::vgeom::GlSize,const float*){}
void visFakeUniformMatrix4fv(graphics::vgeom::GlInt,graphics::vgeom::GlSize,graphics::vgeom::GlBoolean,const float*){}
void visFakeDispatch(graphics::vgeom::GlUInt x,graphics::vgeom::GlUInt,graphics::vgeom::GlUInt){++gVisibilityFakeGl.dispatches;gVisibilityFakeGl.lastDrawCount=x;}
void visFakeBarrier(graphics::vgeom::GlBitfield){}
void visFakeBindFramebuffer(graphics::vgeom::GlEnum,graphics::vgeom::GlUInt){}
void visFakeDrawBuffers(graphics::vgeom::GlSize,const graphics::vgeom::GlEnum*){}
void visFakeViewport(graphics::vgeom::GlInt,graphics::vgeom::GlInt,graphics::vgeom::GlSize,graphics::vgeom::GlSize){}
void visFakeClearBufferU(graphics::vgeom::GlEnum,graphics::vgeom::GlInt,const graphics::vgeom::GlUInt*){}
void visFakeClearBufferF(graphics::vgeom::GlEnum,graphics::vgeom::GlInt,const float*){}
void visFakeClear(graphics::vgeom::GlBitfield){}
void visFakeClearDepth(double){}
void visFakeDepthFunc(graphics::vgeom::GlEnum){}
void visFakeEnable(graphics::vgeom::GlEnum){}
void visFakeDisable(graphics::vgeom::GlEnum){}
void visFakeDepthMask(graphics::vgeom::GlBoolean){}
void visFakeActiveTexture(graphics::vgeom::GlEnum){}
void visFakeBindTexture(graphics::vgeom::GlEnum,graphics::vgeom::GlUInt){}
void visFakeMultiDraw(graphics::vgeom::GlEnum,graphics::vgeom::GlEnum,const void*,graphics::vgeom::GlSize count,graphics::vgeom::GlSize){++gVisibilityFakeGl.multiDraws;gVisibilityFakeGl.lastDrawCount=static_cast<std::uint32_t>(count);}
void visFakeDrawArrays(graphics::vgeom::GlEnum,graphics::vgeom::GlInt,graphics::vgeom::GlSize){++gVisibilityFakeGl.drawArrays;}
graphics::vgeom::GlEnum visFakeFramebufferStatus(graphics::vgeom::GlEnum){return 0x8CD5u;}
}
#endif

namespace {

struct Record { core::Vec3 p{}, r{}, s{1,1,1}; core::EntityId parent{}; };
class MockScene final : public core::ISceneBridge {
public:
    std::unordered_map<core::EntityId, Record> data;
    std::optional<core::Vec3> getEntityPosition(core::EntityId id) const override { auto i=data.find(id);return i==data.end()?std::nullopt:std::optional<core::Vec3>(i->second.p); }
    bool setEntityPosition(core::EntityId id,const core::Vec3& p) override { auto i=data.find(id);if(i==data.end())return false;i->second.p=p;return true; }
    std::optional<core::Vec3> getEntityRotation(core::EntityId id) const override { auto i=data.find(id);return i==data.end()?std::nullopt:std::optional<core::Vec3>(i->second.r); }
    bool setEntityRotation(core::EntityId id,const core::Vec3& r) override { auto i=data.find(id);if(i==data.end())return false;i->second.r=r;return true; }
    std::optional<core::EntityId> getEntityParent(core::EntityId id) const override { auto i=data.find(id);if(i==data.end()||!i->second.parent)return std::nullopt;return i->second.parent; }
    std::optional<core::Vec3> getEntityScale(core::EntityId id) const override { auto i=data.find(id);return i==data.end()?std::nullopt:std::optional<core::Vec3>(i->second.s); }
    std::optional<bool> isEntityVisible(core::EntityId) const override { return true; }
    bool setEntityVisible(core::EntityId,bool) override { return true; }
};

void testPhysicsHierarchy() {
    MockScene scene;
    scene.data[core::EntityId{1}] = Record{{10,0,0},{0,0,90},{2,2,2},{}};
    scene.data[core::EntityId{2}] = Record{{1,0,0},{0,0,0},{1,1,1},core::EntityId{1}};
    const auto world = physics::hierarchy::toWorld(scene,core::EntityId{2});
    assert(std::abs(world.position.x-10)<0.001f && std::abs(world.position.y-2)<0.001f);
    const auto parentWorld=physics::hierarchy::toWorld(scene,core::EntityId{1});
    const auto local=physics::hierarchy::toLocal(parentWorld,world);
    assert(std::abs(local.position.x-1)<0.001f);
    auto singular=parentWorld;singular.scale.x=0;assert(!physics::hierarchy::tryToLocal(singular,world));
    physics::ShapeDesc shape;shape.type=physics::ShapeType::Box;shape.halfExtents={1,2,3};
    physics::hierarchy::scaleShape(shape,{2,3,4});assert(shape.halfExtents==core::Vec3(2,6,12));
    scene.data[core::EntityId{1}].parent=core::EntityId{2};bool cycle=false;
    (void)physics::hierarchy::toWorld(scene,core::EntityId{1},&cycle);assert(cycle);
}

void testSprites() {
    animation::sprite::SpriteFrames frames;
    animation::sprite::Clip clip;clip.name="Walk";clip.fps=10;clip.mode=animation::sprite::PlaybackMode::PingPong;
    for(int i=0;i<3;++i){animation::sprite::Frame f;f.texture="walk.png";if(i==1)f.events.push_back("footstep");clip.frames.push_back(f);}
    frames.clips.push_back(clip);assert(frames.validate());
    auto json=frames.toJson();animation::sprite::SpriteFrames parsed;assert(animation::sprite::SpriteFrames::fromJson(json,parsed));
    animation::sprite::Player player;animation::sprite::play(parsed.clips[0],player);int events=0;
    animation::sprite::advance(parsed.clips[0],player,0.21f,[&](const auto&){++events;});
    assert(player.frame==2&&events>=1);
    animation::sprite::Clip oneShot=clip;oneShot.mode=animation::sprite::PlaybackMode::OneShot;oneShot.fps=1;
    animation::sprite::play(oneShot,player);animation::sprite::advance(oneShot,player,8.0f);
    assert(!player.playing && player.frame==2);
}

void testAnimatedMaterial() {
    material::animated::Definition definition;
    definition.flipbookColumns=4;definition.flipbookRows=2;definition.flipbookFps=10;
    definition.uvPanX=0.1f;definition.uvRotationDeg=45.0f;
    material::animated::Track emissive;emissive.name="emissive";emissive.type=material::animated::TrackType::Emissive;
    emissive.keys={{0,0},{1,4}};definition.tracks.push_back(emissive);
    assert(definition.validate());
    const auto frame=definition.evaluateFrame(0.25f);
    assert(frame.flipbookFrame==2 && frame.flipbookColumn==2 && frame.flipbookRow==0);
    assert(std::abs(frame.uvOffsetX-0.025f)<0.001f);
    assert(std::abs(frame.parameters.at("emissive")-1.0f)<0.001f);
    const auto json=definition.toJson();material::animated::Definition parsed;
    assert(material::animated::Definition::fromJson(json,parsed));
    assert(parsed.evaluateFrame(0.25f).flipbookFrame==2);
    const auto glsl=parsed.glsl330();
    assert(glsl.find("irrcry_flipbook_uv")!=std::string::npos);
    assert(glsl.find("u_irrcry_track_emissive")!=std::string::npos);
    material::animated::Definition invalid=definition;invalid.tracks.push_back(emissive);
    assert(!invalid.validate());
}

void testUpscale() {
    graphics::upscaling::FrameInputs frame;frame.color.width=2;frame.color.height=2;
    frame.color.rgba={1,0,0,1, 0,1,0,1, 0,0,1,1, 1,1,1,1};
    graphics::upscaling::CpuTemporalUpscaler upscaler;
    auto output=upscaler.process(frame);assert(output.valid());
    frame.outputWidth=4;frame.outputHeight=4;
    output=upscaler.process(frame,0.0f);assert(output.valid()&&output.width==4&&output.height==4);
    assert(output.rgba.size()==64);
    assert(std::abs(output.rgba[3]-1.0f)<0.001f);
    assert(std::abs(graphics::upscaling::internalScale(graphics::upscaling::Quality::Performance50)-0.5f)<0.001f);
    graphics::upscaling::BudgetGuard guard;guard.update(4);guard.update(4);guard.update(4);assert(guard.fallback());
    for (int i = 0; i < 8; ++i) guard.update(0.5f);
    assert(!guard.fallback());
    graphics::upscaling::AsyncTemporalUpscaler async;
    auto future=async.submit(frame);auto asyncResult=future.get();assert(asyncResult.valid()&&asyncResult.width==4);
    std::future<graphics::upscaling::Image> queued;assert(async.trySubmit(frame,0.0f,queued));assert(queued.get().valid());

    graphics::upscaling::FrameInputs previous;previous.color.width=2;previous.color.height=2;
    previous.color.rgba={.8f,0,0,1, .2f,0,0,1, .2f,0,0,1, .8f,0,0,1};previous.depth.assign(4,.1f);
    graphics::upscaling::CpuTemporalUpscaler depthAware;depthAware.process(previous);
    graphics::upscaling::FrameInputs current;current.color.width=2;current.color.height=2;
    current.color.rgba={.2f,0,0,1, .8f,0,0,1, .8f,0,0,1, .2f,0,0,1};current.depth.assign(4,.9f);
    auto rejected=depthAware.process(current,.88f);assert(std::abs(rejected.rgba[0]-.2f)<.001f);

    graphics::upscaling::CpuTemporalUpscaler motionAware;
    graphics::upscaling::FrameInputs historyFrame;historyFrame.color.width=2;historyFrame.color.height=2;
    historyFrame.color.rgba={1,0,0,1,1,0,0,1,1,0,0,1,1,0,0,1};
    motionAware.process(historyFrame);
    graphics::upscaling::FrameInputs displaced;displaced.color.width=2;displaced.color.height=2;
    displaced.color.rgba={0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1};
    displaced.motionX.assign(4,-100.0f);displaced.motionY.assign(4,0.0f);
    const auto noHistory=motionAware.process(displaced,0.98f);
    assert(std::abs(noHistory.rgba[0])<0.001f && std::abs(noHistory.rgba[1]-1.0f)<0.001f);
}

struct FakeGlState { static inline std::uint32_t next{1};static inline std::uint32_t bound{};static inline std::uint32_t target{};static inline std::size_t allocated{};static inline std::size_t deleted{}; };
void fakeGenBuffers(int count,std::uint32_t* ids){for(int i=0;i<count;++i)ids[i]=FakeGlState::next++;}
void fakeBindBuffer(std::uint32_t target,std::uint32_t id){FakeGlState::target=target;FakeGlState::bound=id;}
void fakeBufferData(std::uint32_t target,std::ptrdiff_t bytes,const void*,std::uint32_t){FakeGlState::target=target;FakeGlState::allocated=static_cast<std::size_t>(bytes);}
void fakeDeleteBuffers(int count,const std::uint32_t*){FakeGlState::deleted+=static_cast<std::size_t>(count);}
class FakeInterop final:public graphics::upscaling::IGlSyclBufferInteropAdapter {
public:
    bool registerGlBuffer(unsigned slot,std::uint32_t id,std::size_t bytes,std::string*)override{if(static_cast<int>(slot)==failRegisterSlot)return false;registered[slot]=id;size=bytes;return id!=0;}
    void unregisterGlBuffer(unsigned slot)noexcept override{registered.erase(slot);}
    bool acquire(unsigned slot,std::uint64_t,std::uint64_t& event)override{if(active.contains(slot))return false;active.insert(slot);event=next++;return true;}
    bool release(unsigned slot,std::uint64_t& event)override{if(!active.erase(slot))return false;event=next++;complete.insert(event);return true;}
    bool ready(std::uint64_t event)override{return complete.contains(event);}
    std::unordered_map<unsigned,std::uint32_t> registered;std::unordered_set<unsigned> active;std::unordered_set<std::uint64_t> complete;std::uint64_t next{1};std::size_t size{};int failRegisterSlot{-1};
};
void testPboRing() {
    FakeGlState::allocated=0;FakeGlState::deleted=0;FakeInterop adapter;
    graphics::upscaling::OpenGlBufferApi api{fakeGenBuffers,fakeBindBuffer,fakeBufferData,fakeDeleteBuffers};
    {
        FakeInterop failingAdapter; failingAdapter.failRegisterSlot=1;
        graphics::upscaling::GlPboInteropRing failedRing(api,failingAdapter,3);
        std::string failure;
        assert(!failedRing.initialize(2048,&failure));
        assert(failedRing.buffer(0)==0 && failingAdapter.registered.empty());
        failingAdapter.failRegisterSlot=-1;
        assert(failedRing.initialize(2048,&failure));
        failedRing.shutdown();
    }
    {
        graphics::upscaling::GlPboInteropRing ring(api,adapter,3,graphics::upscaling::PboTarget::PixelPack);std::string error;
        assert(ring.initialize(4096,&error));assert(ring.slotCount()==3&&ring.bytesPerSlot()==4096);
        assert(FakeGlState::allocated==4096&&adapter.registered.size()==3);
        assert(FakeGlState::target==0x88EBu); // GL_PIXEL_PACK_BUFFER for framebuffer readback.
        unsigned slot=99;assert(ring.acquireForCompute(0,slot));assert(ring.buffer(slot)!=0);
        assert(ring.releaseCompute(slot)&&ring.ready(slot));
        assert(!ring.ready(99));
    }
    assert(adapter.registered.empty()&&FakeGlState::deleted==9);
}

void testAtlasAndSorting() {
    auto atlas=scene2d::packAtlas({{1,32,32},{2,16,16}},128,128,2);assert(atlas.valid&&atlas.sprites.size()==2);
    auto cells = scene2d::gridSliceRects(65, 34, 16, 16, 100);
    assert(cells.size() == 8 && cells.front().id == 100 && cells.back().x == 48 && cells.back().y == 16);
    assert(scene2d::gridSliceRects(64, 32, 0, 16).empty());
    auto nine=scene2d::nineSliceQuad(100,50,5,5,5,5);assert(nine.size()==16);
    assert(scene2d::nineSliceQuad(0,50,5,5,5,5).empty());

    engine::Scene2DService scene;
    auto parent = scene.createNode2D(engine::Node2DKind::Node2D, "parent");
    auto child = scene.createNode2D(engine::Node2DKind::Sprite2D, "child", parent);
    core::Transform2D parentTf; parentTf.positionPx={10,0}; parentTf.rotationDeg=90; parentTf.scale={2,2};
    core::Transform2D childTf; childTf.positionPx={2,0}; childTf.scale={1,1};
    assert(scene.setNode2DTransform(parent,parentTf)); assert(scene.setNode2DTransform(child,childTf));
    const auto world = scene.computeWorldTransform2D(child);
    assert(std::abs(world.positionPx.x-10.0f)<0.001f && std::abs(world.positionPx.y-4.0f)<0.001f);
    const auto pivot = scene.transformPointToWorldPx(child,{1,0});
    assert(std::abs(pivot.x-10.0f)<0.001f && std::abs(pivot.y-6.0f)<0.001f);
    auto* childRecord = scene.findNode2DMutable(child); assert(childRecord != nullptr);
    childRecord->sizePx = {10, 4};
    const auto bounds = scene.computeWorldAabbPx(child);
    assert(std::abs(bounds.w-8.0f)<0.001f && std::abs(bounds.h-20.0f)<0.001f);

    // CharacterBody2D movement and tile collision are evaluated in world
    // coordinates and written back into the parent-local transform.
    scene.clear();
    auto physicsParent = scene.createNode2D(engine::Node2DKind::Node2D, "physics-parent");
    core::Transform2D physicsParentTf; physicsParentTf.positionPx={100,0}; physicsParentTf.rotationDeg=90; physicsParentTf.scale={2,2};
    scene.setNode2DTransform(physicsParent, physicsParentTf);
    auto character = scene.createNode2D(engine::Node2DKind::CharacterBody2D, "character", physicsParent);
    core::Transform2D characterTf; characterTf.positionPx={56,0};
    scene.setNode2DTransform(character, characterTf);
    scene.findNode2DMutable(character)->sizePx={20,20};
    scene.tileMap().clear();
    scene.tileMap().setTile(4,3,static_cast<int>(engine::TileKind::SolidStone),false);
    assert(scene.moveAndSlide2D(character,{1000,0},0.05f));
    const auto characterWorld=scene.computeWorldPositionPx(character);
    assert(std::abs(characterWorld.x-108.0f)<0.01f);
    assert(std::abs(scene.findNode2DMutable(character)->transform.positionPx.x-56.0f)<0.01f);
    assert(std::abs(scene.findNode2DMutable(character)->transform.positionPx.y+4.0f)<0.01f);
    assert(std::abs(scene.findNode2DMutable(character)->velocityPx.x)<0.001f);

    auto back=scene.createNode2D(engine::Node2DKind::Sprite2D,"back");
    auto front=scene.createNode2D(engine::Node2DKind::Sprite2D,"front");
    scene.setNodeSorting(back,"Background",0,engine::SpriteSortPoint::Center);
    scene.setNodeSorting(front,"Foreground",0,engine::SpriteSortPoint::Pivot);
    auto order=scene.drawOrderSorted();assert(order.size()>=2);
    const auto backIt=std::find(order.begin(),order.end(),back);
    const auto frontIt=std::find(order.begin(),order.end(),front);
    assert(backIt < frontIt);

    // SortingGroup must be emitted as one contiguous draw unit, even if its
    // children have different depths and an unrelated sprite lies between them.
    auto groupA=scene.createNode2D(engine::Node2DKind::Sprite2D,"group-a");
    auto other=scene.createNode2D(engine::Node2DKind::Sprite2D,"other");
    auto groupB=scene.createNode2D(engine::Node2DKind::Sprite2D,"group-b");
    core::Transform2D aTf; aTf.positionPx={0,10};
    core::Transform2D oTf; oTf.positionPx={0,15};
    core::Transform2D bTf; bTf.positionPx={0,20};
    scene.setNode2DTransform(groupA,aTf); scene.setNode2DTransform(other,oTf); scene.setNode2DTransform(groupB,bTf);
    scene.setNodeSorting(groupA,"Default",0,engine::SpriteSortPoint::Center,{},77);
    scene.setNodeSorting(groupB,"Default",0,engine::SpriteSortPoint::Center,{},77);
    scene.setNodeSorting(other,"Default",0,engine::SpriteSortPoint::Center);
    order=scene.drawOrderSorted();
    const auto aIt=std::find(order.begin(),order.end(),groupA);
    const auto bIt=std::find(order.begin(),order.end(),groupB);
    assert(aIt != order.end() && bIt != order.end());
    const auto distance=std::distance(aIt,bIt);
    assert(distance == 1 || distance == -1);
    scene.setTransparencySortMode(engine::TransparencySortMode::CustomAxis,{1,0,0});
}

#if IRCRY_TEST_HAS_VIRTUAL_GEOMETRY
void testVgeom() {
    graphics::vgeom::MeshInput mesh;mesh.vertices={{{0,0,0}},{{1,0,0}},{{1,1,0}},{{0,1,0}}};mesh.indices={0,1,2,0,2,3};
    auto built=graphics::vgeom::build(mesh);std::string error;assert(graphics::vgeom::validate(built,&error));
    assert(built.clusters.size()==1&&built.clusters[0].localIndices.size()==6);
    graphics::vgeom::MeshInput many;
    many.vertices={{{0,0,0}},{{1,0,0}},{{0,1,0}}};
    for(std::uint32_t t=0;t<129;++t)many.indices.insert(many.indices.end(),{0,1,2});
    auto hierarchy=graphics::vgeom::build(many);assert(graphics::vgeom::validate(hierarchy,&error));
    assert(hierarchy.clusters.size()==2); // 128-triangle cluster limit
    for(const auto& cluster:hierarchy.clusters){assert(cluster.localIndices.size()/3<=128);assert(cluster.vertices.size()<=64);}
    assert(hierarchy.nodes[hierarchy.rootNode].clusterCount==hierarchy.clusters.size());
    const auto path=std::filesystem::temp_directory_path()/"irrcry_rev9_vgeom_test.easset";
    assert(graphics::vgeom::saveEAsset(path,hierarchy,&error));
    graphics::vgeom::BuiltMesh loaded;assert(graphics::vgeom::loadEAsset(path,loaded,&error));
    assert(loaded.clusters.size()==hierarchy.clusters.size()&&loaded.nodes.size()==hierarchy.nodes.size());
    std::filesystem::remove(path);
    float standardDepth[16];for(auto& z:standardDepth)z=.2f;
    graphics::vgeom::HzbPyramid standard;assert(standard.build(standardDepth,4,4));
    assert(standard.occluded(0,0,2,2,.9f));assert(!standard.occluded(0,0,2,2,.1f));
    float reverseDepth[16];for(auto& z:reverseDepth)z=.8f;
    graphics::vgeom::HzbPyramid reversed;assert(reversed.build(reverseDepth,4,4,graphics::vgeom::DepthConvention::ReversedZ));
    assert(reversed.occluded(0,0,2,2,.1f));assert(!reversed.occluded(0,0,2,2,.9f));
    assert(!standard.occluded(-1,0,2,2,.9f));
    assert(graphics::vgeom::choosePath(true,true,true)==graphics::vgeom::RenderPath::Virtualized);
    assert(graphics::vgeom::choosePath(true,true,false)==graphics::vgeom::RenderPath::Virtualized);
    assert(graphics::vgeom::choosePath(true,false,true)==graphics::vgeom::RenderPath::ClassicLod);
    assert(graphics::vgeom::choosePath(false,true,true)==graphics::vgeom::RenderPath::ClassicLod);

    // QEM must reduce a connected grid while preserving valid triangle topology.
    graphics::vgeom::MeshInput grid;
    constexpr std::uint32_t gridSize=12;
    for(std::uint32_t y=0;y<gridSize;++y)for(std::uint32_t x=0;x<gridSize;++x)
        grid.vertices.push_back({{static_cast<float>(x),static_cast<float>(y),0.02f*std::sin(static_cast<float>(x*y))}});
    for(std::uint32_t y=0;y+1<gridSize;++y)for(std::uint32_t x=0;x+1<gridSize;++x){
        const auto a=y*gridSize+x,b=a+1,c=a+gridSize+1,d=a+gridSize;
        grid.indices.insert(grid.indices.end(),{a,b,c,a,c,d});
    }
    graphics::vgeom::QemOptions qemOptions;qemOptions.targetTriangleRatio=0.65f;qemOptions.preserveBoundaries=true;
    graphics::vgeom::SimplifyResult simplified;
    assert(graphics::vgeom::simplifyQem(grid,qemOptions,simplified,&error));
    assert(simplified.resultTriangles < simplified.originalTriangles);
    assert(simplified.mesh.indices.size()==static_cast<std::size_t>(simplified.resultTriangles)*3u);
    for(auto index:simplified.mesh.indices)assert(index<simplified.mesh.vertices.size());
    std::array<float,2> lodRatios{0.8f,0.55f};std::vector<graphics::vgeom::LodLevel> lods;
    assert(graphics::vgeom::buildLodChainQem(grid,lodRatios,lods,qemOptions,&error));
    assert(lods.size()==2&&lods[1].simplified.resultTriangles<=lods[0].simplified.resultTriangles);
    graphics::vgeom::MeshInput invalid=grid;invalid.indices[0]=999999;
    assert(!graphics::vgeom::simplifyQem(invalid,qemOptions,simplified,&error));

    // Exercise the GL 4.3 GPU-driven pass orchestration with a fake dispatch table.
    gVisibilityFakeGl={};graphics::vgeom::OpenGL43Functions gl{};
    gl.GenBuffers=visFakeGenBuffers;gl.DeleteBuffers=visFakeDeleteBuffers;gl.BindBuffer=visFakeBindBuffer;gl.BufferData=visFakeBufferData;gl.BindBufferBase=visFakeBindBufferBase;
    gl.GenVertexArrays=visFakeGenVertexArrays;gl.DeleteVertexArrays=visFakeDeleteVertexArrays;gl.BindVertexArray=visFakeBindVertexArray;gl.EnableVertexAttribArray=visFakeEnableAttrib;gl.VertexAttribPointer=visFakeVertexAttrib;gl.VertexAttribIPointer=visFakeVertexAttribI;
    gl.UseProgram=visFakeUseProgram;gl.GetUniformLocation=visFakeGetUniform;gl.Uniform1i=visFakeUniform1i;gl.Uniform1ui=visFakeUniform1ui;gl.Uniform1f=visFakeUniform1f;gl.Uniform2i=visFakeUniform2i;gl.Uniform3f=visFakeUniform3f;gl.Uniform4fv=visFakeUniform4fv;gl.UniformMatrix4fv=visFakeUniformMatrix4fv;
    gl.DispatchCompute=visFakeDispatch;gl.MemoryBarrier=visFakeBarrier;gl.BindFramebuffer=visFakeBindFramebuffer;gl.DrawBuffers=visFakeDrawBuffers;gl.Viewport=visFakeViewport;gl.ClearBufferuiv=visFakeClearBufferU;gl.ClearBufferfv=visFakeClearBufferF;gl.Clear=visFakeClear;gl.ClearDepth=visFakeClearDepth;gl.DepthFunc=visFakeDepthFunc;gl.Enable=visFakeEnable;gl.Disable=visFakeDisable;gl.DepthMask=visFakeDepthMask;gl.ActiveTexture=visFakeActiveTexture;gl.BindTexture=visFakeBindTexture;gl.MultiDrawElementsIndirect=visFakeMultiDraw;gl.DrawArrays=visFakeDrawArrays;gl.CheckFramebufferStatus=visFakeFramebufferStatus;
    graphics::vgeom::OpenGL43VisibilityBufferRenderer renderer;
    graphics::vgeom::VisibilityPrograms programs{11,12,13};
    graphics::vgeom::VisibilityTargets targets{21,22,31,32,33,0,34,35,1};
    assert(renderer.initialize(gl,programs,targets,&error));
    graphics::vgeom::VisibilityScene gpuScene;gpuScene.vertices.resize(3);
    gpuScene.vertices[0].position[0]=0;gpuScene.vertices[1].position[0]=1;gpuScene.vertices[2].position[1]=1;
    for(auto& v:gpuScene.vertices)v.normal[2]=1;
    gpuScene.indices={0,1,2};graphics::vgeom::GpuClusterRecord cluster;cluster.sphere[3]=1;cluster.geometry[0]=0;cluster.geometry[1]=3;cluster.geometry[2]=0;cluster.geometry[3]=3;cluster.cone[3]=-1;gpuScene.clusters.push_back(cluster);
    graphics::vgeom::GpuInstanceRecord instance;for(int i=0;i<4;++i){instance.world[i*5]=1;instance.normal[i*5]=1;}gpuScene.instances.push_back(instance);
    gpuScene.candidates.push_back({0,0,0,0});assert(renderer.uploadScene(gpuScene,&error));
    graphics::vgeom::VisibilityFrame frame;frame.width=640;frame.height=480;frame.viewProjection[0]=frame.viewProjection[5]=frame.viewProjection[10]=frame.viewProjection[15]=1;
    graphics::vgeom::VisibilityFrameStats frameStats;assert(renderer.renderFrame(frame,&frameStats,&error));
    assert(gVisibilityFakeGl.dispatches==1&&gVisibilityFakeGl.multiDraws==1&&gVisibilityFakeGl.drawArrays==1);
    assert(frameStats.usedGpuCulling&&frameStats.ranResolve&&frameStats.candidatesDispatched==1);
    // Seven SSBO bindings are expected: six for the compute pass, then the material buffer for resolve.
    assert(gVisibilityFakeGl.storageBindings.size()==7);
    assert(gVisibilityFakeGl.storageBindings[0]==std::make_pair(0u,2u)); // clusters
    assert(gVisibilityFakeGl.storageBindings[1]==std::make_pair(1u,3u)); // candidates
    assert(gVisibilityFakeGl.storageBindings[2]==std::make_pair(2u,4u)); // instances
    assert(gVisibilityFakeGl.storageBindings[3]==std::make_pair(3u,1u)); // source vertices
    assert(gVisibilityFakeGl.storageBindings[4]==std::make_pair(4u,5u)); // output vertices
    assert(gVisibilityFakeGl.storageBindings[5]==std::make_pair(5u,7u)); // indirect commands
    assert(gVisibilityFakeGl.storageBindings[6]==std::make_pair(4u,34u)); // material SSBO during resolve
    renderer.shutdown();
}
#endif


}

static void testCudaSm30BackendAndCpuFallback() {
    using namespace graphics::upscaling;
    CudaSm30NrBackend cuda;
    std::string error;
    const bool available = cuda.initialize(&error);
    if (available) {
        assert(cuda.initialized());
        assert(cuda.deviceInfo().computeMajor == 3);
        assert(!cuda.deviceInfo().name.empty());
    } else {
        // Missing CUDA 10.2 runtime/library or a non-Kepler host is a valid
        // condition; the engine's portable temporal path must still work.
        assert(!error.empty());
        assert(!cuda.initialized());
    }

    FrameInputs inputs;
    inputs.color.width = 2;
    inputs.color.height = 2;
    inputs.color.rgba = {1,0,0,1, 0,1,0,1, 0,0,1,1, 1,1,1,1};
    CpuTemporalUpscaler cpu;
    const Image output = cpu.process(inputs, 0.88f);
    assert(output.valid() && output.width == 2 && output.height == 2);
    assert(output.rgba.size() == inputs.color.rgba.size());

    // GL fence polling is intentionally non-blocking (timeout=0).
    auto ready = [](void*, unsigned int, std::uint64_t) -> unsigned int { return 0x911A; };
    auto pending = [](void*, unsigned int, std::uint64_t) -> unsigned int { return 0x911B; };
    assert(cuda.pollGlFence(reinterpret_cast<void*>(1), ready) == GlFencePoll::Ready);
    assert(cuda.pollGlFence(reinterpret_cast<void*>(1), pending) == GlFencePoll::Pending);
    cuda.shutdown();
}

int main() {
    testCudaSm30BackendAndCpuFallback();
    testPhysicsHierarchy();testSprites();testAnimatedMaterial();testUpscale();testPboRing();testAtlasAndSorting();
#if IRCRY_TEST_HAS_VIRTUAL_GEOMETRY
    testVgeom();
#endif
    std::cout << "Rev9 tests passed\n";
    return 0;
}
