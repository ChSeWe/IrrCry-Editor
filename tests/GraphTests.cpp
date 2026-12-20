#include "graph/GraphCompiler.h"
#include "graph/GraphModel.h"
#include "graph/GraphSerializer.h"
#include "graph/NodeRegistry.h"
#include "graph/GraphEvaluator.h"
#include "runtime/Profiler.h"
#include "events/EventBus.h"
#include <cstring>

#include <cassert>
#include <iostream>
#include <cstdint>
#include <vector>

using namespace irrcry;

int main() {
    auto& registry = graph::NodeRegistry::instance();
    assert(registry.findDescriptor("Logic:Branch") != nullptr);
    assert(registry.findDescriptor("Debug:Print") != nullptr);
    assert(registry.findDescriptor("Event:Send") != nullptr);
    assert(registry.findDescriptor("Event:OnReceive") != nullptr);
    assert(registry.findDescriptor("Physics:OnTriggerExit") != nullptr);

    graph::Graph graphModel;
    const auto branchId = registry.createNodeInstance(graphModel, "Logic:Branch", 0.0f, 0.0f);
    const auto printId = registry.createNodeInstance(graphModel, "Debug:Print", 240.0f, 0.0f);
    assert(branchId.isValid());
    assert(printId.isValid());

    const auto* branch = graphModel.findNode(branchId);
    const auto* print = graphModel.findNode(printId);
    assert(branch != nullptr && print != nullptr);

    const auto* trueOutput = branch->findOutput("True");
    const auto* execInput = print->findInput("In");
    assert(trueOutput != nullptr && execInput != nullptr);

    std::string reason;
    assert(graphModel.canConnect(trueOutput->id, execInput->id, &reason));
    const auto linkId = graphModel.addLink(trueOutput->id, execInput->id);
    assert(linkId.isValid());
    assert(graphModel.links().size() == 1u);

    const std::string xml = graph::GraphSerializer::toXml(graphModel);
    assert(!xml.empty());

    graph::Graph roundTripped;
    std::string error;
    assert(graph::GraphSerializer::fromXml(xml, roundTripped, &error));
    assert(roundTripped.nodes().size() == graphModel.nodes().size());
    assert(roundTripped.links().size() == graphModel.links().size());
    assert(roundTripped.findNode(branchId) != nullptr);

    std::vector<std::uint8_t> compiledBytes;
    assert(graph::GraphCompiler::compile(roundTripped, compiledBytes, &error));
    assert(compiledBytes.size() > graph::GraphCompiler::HeaderSize);
    assert(compiledBytes[0] == static_cast<std::uint8_t>('I'));
    assert(compiledBytes[1] == static_cast<std::uint8_t>('C'));
    assert(compiledBytes[2] == static_cast<std::uint8_t>('G'));
    assert(compiledBytes[3] == static_cast<std::uint8_t>('R'));

    graph::Graph binaryRoundTrip;
    assert(graph::GraphCompiler::load(compiledBytes, binaryRoundTrip, &error));
    assert(binaryRoundTrip.nodes().size() == roundTripped.nodes().size());
    assert(binaryRoundTrip.links().size() == roundTripped.links().size());

    auto corrupted = compiledBytes;
    corrupted.back() ^= 0x5Au;
    graph::Graph rejectedGraph;
    assert(!graph::GraphCompiler::load(corrupted, rejectedGraph, &error));
    assert(error.find("checksum") != std::string::npos);

    // Graph-originated named and physics events are also published through the
    // same bounded EventBus used by runtime input/physics modules.
    events::EventBus eventBus;
    int namedEvents = 0;
    int triggerExits = 0;
    const auto namedToken = eventBus.subscribe(events::hashEvent("GraphEventTest"), [&](events::EventView& view) {
        assert(view.payload.size() == sizeof(events::NamedEventPayload));
        events::NamedEventPayload payload{};
        std::memcpy(&payload, view.payload.data(), sizeof(payload));
        assert(payload.entity == 42 && payload.payloadSize == 4);
        assert(std::string(payload.payload, payload.payloadSize) == "data");
        ++namedEvents;
    });
    const auto physicsToken = eventBus.subscribe(events::OnTriggerExit, [&](events::EventView& view) {
        assert(view.payload.size() == sizeof(events::PhysicsEvent));
        events::PhysicsEvent payload{};
        std::memcpy(&payload, view.payload.data(), sizeof(payload));
        assert(payload.entityA == 7 && payload.entityB == 9);
        ++triggerExits;
    });
    graph::GraphEvaluator evaluator;
    auto& globalProfiler = runtime::Profiler::global();
    globalProfiler.reset("Graph.Evaluator.Tick");
    evaluator.tick(roundTripped, 1.0f / 60.0f);
#if !defined(IRCRY_PROFILER_ENABLED) || IRCRY_PROFILER_ENABLED
    assert(globalProfiler.stats("Graph.Evaluator.Tick").samples == 1u);
#else
    assert(globalProfiler.stats("Graph.Evaluator.Tick").samples == 0u);
#endif
    evaluator.setEventBus(&eventBus);
    evaluator.triggerNamedEvent(roundTripped, "GraphEventTest", core::EntityId{42}, "data");
    evaluator.triggerPhysicsEvent(roundTripped, graph::GraphEvaluator::PhysicsGraphEventKind::TriggerExit,
                                  core::EntityId{7}, core::EntityId{9});
    assert(eventBus.dispatchQueued() == 2);
    assert(namedEvents == 1 && triggerExits == 1);
    assert(eventBus.unsubscribe(namedToken) && eventBus.unsubscribe(physicsToken));

    std::cout << "Graph tests passed: nodes=" << roundTripped.nodes().size()
              << ", links=" << roundTripped.links().size() << '\n';
    return 0;
}
