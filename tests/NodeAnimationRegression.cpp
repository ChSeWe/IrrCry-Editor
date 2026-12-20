#include "graph/NodeRegistry.h"
#include "graph/GraphCompiler.h"
#include "engine/TrackViewService.h"
#include "runtime/AdvancedAnimation.h"
#include "runtime/AnimationStateMachine.h"
#include "material/MaterialGraph.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <filesystem>
#include <unordered_map>

using namespace irrcry;

int main() {
    auto& registry = graph::NodeRegistry::instance();
    assert(registry.findDescriptor("Math:MultiplyAdd"));
    assert(registry.findDescriptor("Quaternion:Slerp"));
    assert(registry.findDescriptor("Color:HSVToRGB"));
    assert(registry.findDescriptor("Geometry:Cube"));
    assert(registry.findDescriptor("Geometry:Subdivide"));
    assert(registry.findDescriptor("Geometry:Icosphere"));
    assert(registry.findDescriptor("Geometry:Cylinder"));
    assert(registry.findDescriptor("Geometry:Cone"));
    assert(registry.findDescriptor("Geometry:FlipFaces"));
    assert(registry.findDescriptor("Geometry:MergeByDistance"));
    assert(registry.findDescriptor("Geometry:SampleSurface"));
    assert(registry.findDescriptor("Geometry:SurfaceArea"));
    assert(registry.findDescriptor("Quaternion:Slerp"));

    {
        graph::PortValue geometry = graph::PortValue::makeGeometry(std::make_shared<graph::GeometryData>());
        const auto* cubeNode = registry.findDescriptor("Geometry:Cube");
        std::unordered_map<std::string, graph::PortValue> inputs{{"Size", graph::PortValue::makeFloat(2.0f)}};
        std::unordered_map<std::string, graph::PortValue> outputs;
        graph::GraphNode node;
        graph::NodeExecutionContext context{node, nullptr, 0.0f, 0.0f, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
        context.getInput = [&](const std::string& n) { return inputs.at(n); };
        context.setOutput = [&](const std::string& n, const graph::PortValue& v) { outputs.insert_or_assign(n, v); };
        cubeNode->execute(context);
        geometry = outputs.at("Geometry");
        auto mesh = geometry.asGeometry();
        assert(mesh && mesh->valid() && mesh->positions.size() == 8 && mesh->triangleCount() == 12);
        const auto* areaNode = registry.findDescriptor("Geometry:SurfaceArea");
        std::unordered_map<std::string, graph::PortValue> areaInputs{{"Geometry", geometry}};
        std::unordered_map<std::string, graph::PortValue> areaOutputs;
        graph::GraphNode areaGraphNode; graph::NodeExecutionContext areaContext{areaGraphNode, nullptr, 0.0f, 0.0f, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
        areaContext.getInput = [&](const std::string& n) { return areaInputs.at(n); };
        areaContext.setOutput = [&](const std::string& n, const graph::PortValue& v) { areaOutputs.insert_or_assign(n, v); };
        areaNode->execute(areaContext);
        assert(std::abs(areaOutputs.at("Area").asFloat() - 24.0f) < 1.0e-3f);
        const auto* sampleNode = registry.findDescriptor("Geometry:SampleSurface");
        std::unordered_map<std::string, graph::PortValue> sampleInputs{{"Geometry", geometry}, {"Seed", graph::PortValue::makeInt(17)}};
        std::unordered_map<std::string, graph::PortValue> sampleOutputs;
        graph::GraphNode sampleGraphNode; graph::NodeExecutionContext sampleContext{sampleGraphNode, nullptr, 0.0f, 0.0f, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
        sampleContext.getInput = [&](const std::string& n) { return sampleInputs.at(n); };
        sampleContext.setOutput = [&](const std::string& n, const graph::PortValue& v) { sampleOutputs.insert_or_assign(n, v); };
        sampleNode->execute(sampleContext);
        assert(sampleOutputs.at("Valid").asBool());
        const auto sampled = sampleOutputs.at("Position").asVec3();
        assert(std::isfinite(sampled.x) && std::isfinite(sampled.y) && std::isfinite(sampled.z));
        for (const char* id : {"Geometry:Icosphere", "Geometry:Cylinder", "Geometry:Cone"}) {
            const auto* primitive = registry.findDescriptor(id);
            assert(primitive && primitive->execute);
            std::unordered_map<std::string, graph::PortValue> primitiveOutputs;
            graph::GraphNode primitiveNode;
            graph::NodeExecutionContext primitiveContext{primitiveNode, nullptr, 0.0f, 0.0f, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
            primitiveContext.getInput = [](const std::string&) { return graph::PortValue::makeDefault(core::PortDataType::Float); };
            primitiveContext.setOutput = [&](const std::string& n, const graph::PortValue& v) { primitiveOutputs.insert_or_assign(n, v); };
            primitive->execute(primitiveContext);
            const auto primitiveMesh = primitiveOutputs.at("Geometry").asGeometry();
            assert(primitiveMesh && primitiveMesh->valid() && primitiveMesh->triangleCount() > 0);
        }
        const auto encoded = geometry.serializeToString();
        auto decoded = graph::PortValue::deserializeFromString(core::PortDataType::Geometry, encoded);
        assert(decoded.asGeometry()->positions.size() == 8 && decoded.asGeometry()->indices == mesh->indices);

        graph::Graph graphDoc;
        graph::GraphNode gn; gn.typeId = "Geometry:Cube"; gn.title = "Cube";
        gn.inputs.push_back({{}, {}, "Size", core::PortDataType::Float, core::PortDirection::Input, graph::PortValue::makeFloat(1)});
        gn.outputs.push_back({{}, {}, "Geometry", core::PortDataType::Geometry, core::PortDirection::Output, graph::PortValue::makeGeometry(mesh)});
        graphDoc.addNode(std::move(gn));
        std::vector<std::uint8_t> bytes; std::string error;
        assert(graph::GraphCompiler::compile(graphDoc, bytes, &error));
        graph::Graph roundTrip;
        assert(graph::GraphCompiler::load(bytes, roundTrip, &error));
        assert(roundTrip.nodes().size() == 1);
        assert(roundTrip.nodes()[0].outputs[0].defaultValue.asGeometry()->positions.size() == 8);
    }

    {
        runtime::animation::Skeleton skeleton;
        skeleton.bones.push_back({"root", -1, {0,0,0}, {}, {1,1,1}});
        runtime::animation::AnimationClipData clip; clip.name = "move"; clip.durationSec = 1.0f; clip.looping = false;
        runtime::animation::BoneAnimationTrack track; track.boneIndex = 0;
        track.translations.push_back({0.0f,{0,0,0},{},{1,0,0},runtime::animation::KeyInterpolation::Linear});
        track.translations.push_back({1.0f,{10,0,0},{1,0,0},{},runtime::animation::KeyInterpolation::Linear});
        clip.tracks.push_back(track);
        clip.events.push_back({0.25f, "Footstep", "left"});
        const auto clipJson = runtime::animation::serializeClipJson(clip);
        runtime::animation::AnimationClipData decodedClip; std::string error;
        assert(runtime::animation::parseClipJson(clipJson, decodedClip, &error));
        assert(decodedClip.tracks.size() == 1 && decodedClip.events.size() == 1);
        runtime::animation::Pose pose;
        assert(runtime::animation::sampleClip(skeleton, clip, 0.5f, pose, &error));
        assert(std::abs(pose.local[0].translation.x - 5.0f) < 1e-4f);
        runtime::animation::AnimationLayer layer; layer.pose = pose; layer.weight = 0.5f; layer.boneMask = {1.0f};
        runtime::animation::Pose blended;
        assert(runtime::animation::blendAnimationLayers(runtime::animation::Pose{{runtime::animation::BoneTransform{}}}, std::span<const runtime::animation::AnimationLayer>(&layer,1), blended, &error));
        assert(std::abs(blended.local[0].translation.x - 2.5f) < 1e-4f);

        runtime::animation::PoseAnimator animator;
        assert(animator.setSkeleton(skeleton, &error));
        auto idle = clip; idle.name = "Idle"; idle.events.clear();
        auto run = clip; run.name = "Run"; run.events = {{0.05f, "RunStarted", ""}};
        assert(animator.addClip(idle, &error));
        assert(animator.addClip(run, &error));
        runtime::AnimationTransition transition; transition.from="Idle"; transition.to="Run";
        transition.boolParameter="moving"; transition.fadeDurationSec=0.2f;
        assert(animator.addTransition(transition));
        std::size_t eventCount = 0;
        animator.setEventCallback([&](const std::string&, const runtime::animation::AnimationEventMarker&) { ++eventCount; });
        animator.setBool("moving", true);
        assert(animator.update(0.1f, &error));
        assert(animator.stateMachine().currentState() == "Run");
        assert(animator.stateMachine().transitioning());
        assert(animator.update(0.15f, &error));
        assert(!animator.stateMachine().transitioning());
        assert(eventCount == 1);
        assert(animator.setPlaybackRate(2.0f));
        assert(!animator.setPlaybackRate(9.0f));
        assert(animator.seek(0.25f));
        assert(std::abs(animator.stateMachine().timeInState() - 0.25f) < 1.0e-4f);
        animator.setPaused(true);
        const auto pausedAt = animator.stateMachine().timeInState();
        assert(animator.update(0.2f, &error));
        assert(std::abs(animator.stateMachine().timeInState() - pausedAt) < 1.0e-4f);
        animator.setPaused(false);
        assert(animator.update(0.1f, &error));
        assert(std::abs(animator.stateMachine().timeInState() - (pausedAt + 0.2f)) < 1.0e-4f);
        animator.stop();
        assert(animator.paused());
        assert(std::abs(animator.stateMachine().timeInState()) < 1.0e-4f);
        assert(animator.play("Run", true)); // play after Stop unpauses the animator.
        assert(!animator.paused());

        auto timeZeroClip = idle; timeZeroClip.events = {{0.0f, "Start", ""}};
        runtime::animation::PoseAnimator timeZeroAnimator;
        assert(timeZeroAnimator.setSkeleton(skeleton, &error));
        assert(timeZeroAnimator.addClip(timeZeroClip, &error));
        std::size_t timeZeroEvents = 0;
        timeZeroAnimator.setEventCallback([&](const std::string&, const runtime::animation::AnimationEventMarker&) { ++timeZeroEvents; });
        runtime::animation::AnimationLayer upperBodyLayer;
        upperBodyLayer.pose.local = {{ {4.0f, 0.0f, 0.0f}, {}, {1.0f, 1.0f, 1.0f} }};
        upperBodyLayer.weight = 0.5f;
        upperBodyLayer.boneMask = {1.0f};
        assert(timeZeroAnimator.setLayers({upperBodyLayer}, &error));
        assert(timeZeroAnimator.layerCount() == 1);
        assert(timeZeroAnimator.update(0.01f, &error));
        assert(timeZeroEvents == 1);
        assert(timeZeroAnimator.pose().local.size() == 1);
        assert(timeZeroAnimator.pose().local[0].translation.x > 1.9f);
        timeZeroAnimator.clearLayers();
        assert(timeZeroAnimator.layerCount() == 0);

        const auto clipPath = std::filesystem::temp_directory_path() / "irrcry_animation_regression.eanim.json";
        assert(runtime::animation::saveClipJson(clipPath, clip, &error));
        runtime::animation::AnimationClipData fileClip;
        assert(runtime::animation::loadClipJson(clipPath, fileClip, &error));
        assert(fileClip.name == clip.name && fileClip.events.size() == clip.events.size());
        assert(runtime::animation::saveClipJson(clipPath, fileClip, &error)); // replacement of an existing destination
        std::filesystem::remove(clipPath);
    }

    {
        runtime::AnimationStateMachine sm;
        assert(sm.addClip({"Idle", 1.0f, true}));
        assert(sm.addClip({"Run", 0.8f, true}));
        runtime::AnimationTransition tr; tr.from="Idle";tr.to="Run";tr.boolParameter="moving";tr.expectedValue=true;tr.fadeDurationSec=0.5f;
        assert(sm.addTransition(tr));
        sm.setBool("moving", true); sm.update(0.1f);
        assert(sm.currentState()=="Run" && sm.transitioning());
        assert(std::abs(sm.transitionWeight()-0.2f)<1e-4f);
        sm.update(0.25f); sm.update(0.15f); assert(!sm.transitioning() && sm.transitionWeight()==1.0f);

        runtime::AnimationStateMachine exitMachine;
        assert(exitMachine.addClip({"Loop", 0.1f, true}));
        assert(exitMachine.addClip({"Exit", 1.0f, false}));
        runtime::AnimationTransition exitTransition; exitTransition.from="Loop"; exitTransition.to="Exit";
        exitTransition.hasExitTime=true; exitTransition.exitTimeNormalized=0.9f; exitTransition.fadeDurationSec=0.0f;
        assert(exitMachine.addTransition(exitTransition));
        exitMachine.update(0.15f); // crosses 90% and the loop boundary in one frame
        assert(exitMachine.currentState()=="Exit");
    }

    {
        engine::TrackViewService timeline;
        const core::EntityId actor{42};
        timeline.setDuration(2.0f); timeline.setFrameRate(24.0f);
        timeline.addKeyframe(actor, engine::TrackProperty::PositionX, 0.0f, 0.0f, true, engine::TrackInterpolation::Linear);
        timeline.addKeyframe(actor, engine::TrackProperty::PositionX, 2.0f, 10.0f, true, engine::TrackInterpolation::Linear);
        engine::EntityTrack track{actor, engine::TrackProperty::PositionX, {{0,0,true,engine::TrackInterpolation::Linear,0,0},{2,10,true,engine::TrackInterpolation::Linear,0,0}}};
        assert(std::abs(engine::TrackViewService::evaluateTrackValue(track,1.0f)-5.0f)<1e-4f);
        engine::EntityTrack rotationTrack{actor, engine::TrackProperty::RotY,
            {{0.0f,350.0f,true,engine::TrackInterpolation::Linear,0.0f,0.0f},
             {1.0f,10.0f,true,engine::TrackInterpolation::Linear,0.0f,0.0f}}};
        assert(std::abs(engine::TrackViewService::evaluateTrackValue(rotationTrack,0.5f)-360.0f)<1e-4f);
        timeline.addMarker({1.0f,"Footstep","left"});
        const std::string json = timeline.toJson();
        engine::TrackSequence loaded; std::string error;
        assert(engine::TrackViewService::fromJson(json, loaded, &error));
        assert(loaded.tracks.size()==1 && loaded.markers.size()==1 && loaded.frameRate==24.0f);
        assert(std::abs(timeline.snapTimeToFrame(0.1f)-0.0833333f)<1e-4f);
    }

    std::cout << "Node/animation regression tests passed\n";
    return 0;
}
