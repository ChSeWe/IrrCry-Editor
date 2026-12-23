#include "graph/GraphEvaluator.h"
#include "core/Logger.h"
#include "graph/NodeRegistry.h"
#if defined(IRCRY_HAS_EVENTS) && IRCRY_HAS_EVENTS
#include "events/LevelEventSystem.h"
#endif
#include "runtime/Profiler.h"
#include <algorithm>
#include <cstring>

namespace irrcry::graph {

namespace {
constexpr int kMaxExecDepth = 256;
constexpr std::uint64_t kRootScopeKey = 0;
} // namespace

GraphEvaluator::GraphEvaluator(core::ISceneBridge* sceneBridge)
    : m_sceneBridge(sceneBridge) {}

GraphEvaluator::~GraphEvaluator() {
    if (m_eventBus != nullptr && m_eventBusToken != 0) (void)m_eventBus->unsubscribe(m_eventBusToken);
}

void GraphEvaluator::setEventBus(events::EventBus* eventBus) {
    if (m_eventBus == eventBus) return;
    if (m_eventBus != nullptr && m_eventBusToken != 0) (void)m_eventBus->unsubscribe(m_eventBusToken);
    m_eventBus = eventBus;
    m_eventBusToken = 0;
    m_pendingBusEchoes.clear();
    if (m_eventBus != nullptr) {
        m_eventBusToken = m_eventBus->subscribeAny([this](events::EventView& view) { handleExternalEvent(view); });
    }
}

void GraphEvaluator::reset(const Graph* rootGraph) {
#if defined(IRCRY_HAS_EVENTS) && IRCRY_HAS_EVENTS
    events::clearFlowGraphConditionPoints();
#endif
    m_deltaTime = 0.0f;
    m_elapsedTime = 0.0f;
    m_debugState = DebugState::Idle;
    m_pausedGraph = nullptr;
    m_pausedNodeId = {};
    m_skipBreakpointOnceNode = {};
    m_skipBreakpointOnceGraph = nullptr;
    m_tokensInitialized = false;
    m_tokenValues.clear();
    m_scopes.clear();
    m_execQueue.clear();
    clearRecentTrace();

    if (rootGraph != nullptr) {
        ensureTokensInitialized(*rootGraph);
    }
    notifyDebugState();
}

void GraphEvaluator::clearRecentTrace() {
    m_recentActiveNodes.clear();
    m_recentActiveLinks.clear();
}

void GraphEvaluator::ensureTokensInitialized(const Graph& rootGraph) {
    if (m_tokensInitialized) {
        return;
    }
    m_tokensInitialized = true;
    for (const auto& tok : rootGraph.tokens()) {
        m_tokenValues.emplace(tok.id, tok.initialValue);
    }
}

PortValue GraphEvaluator::runtimeTokenValue(const Graph& rootGraph, core::TokenId tokenId) const {
    if (auto it = m_tokenValues.find(tokenId); it != m_tokenValues.end()) {
        return it->second;
    }
    if (const auto* tok = rootGraph.findToken(tokenId)) {
        return tok->initialValue;
    }
    return {};
}

std::uint64_t GraphEvaluator::makeChildScopeKey(std::uint64_t parentScope, core::NodeId callNodeId) const noexcept {
    // Mix parentScope and callNodeId into a deterministic 64-bit scope key
    return (parentScope * 1315423911ULL) ^ (callNodeId.value + 0x9e3779b97f4a7c15ULL);
}

void GraphEvaluator::toggleBreakpoint(const Graph* graph, core::NodeId nodeId) {
    if (graph == nullptr || !nodeId.isValid()) {
        return;
    }
    auto& set = m_breakpoints[graph];
    if (set.contains(nodeId)) {
        set.erase(nodeId);
    } else {
        set.insert(nodeId);
    }
}

void GraphEvaluator::setBreakpoint(const Graph* graph, core::NodeId nodeId, bool enabled) {
    if (graph == nullptr || !nodeId.isValid()) {
        return;
    }
    if (enabled) {
        m_breakpoints[graph].insert(nodeId);
    } else if (auto it = m_breakpoints.find(graph); it != m_breakpoints.end()) {
        it->second.erase(nodeId);
    }
}

bool GraphEvaluator::hasBreakpoint(const Graph* graph, core::NodeId nodeId) const {
    auto it = m_breakpoints.find(graph);
    return it != m_breakpoints.end() && it->second.contains(nodeId);
}

std::unordered_set<core::NodeId> GraphEvaluator::breakpointsForGraph(const Graph* graph) const {
    auto it = m_breakpoints.find(graph);
    return (it != m_breakpoints.end()) ? it->second : std::unordered_set<core::NodeId>{};
}

std::unordered_set<core::NodeId> GraphEvaluator::recentActiveNodes(const Graph* graph) const {
    auto it = m_recentActiveNodes.find(graph);
    return (it != m_recentActiveNodes.end()) ? it->second : std::unordered_set<core::NodeId>{};
}

std::unordered_set<core::LinkId> GraphEvaluator::recentActiveLinks(const Graph* graph) const {
    auto it = m_recentActiveLinks.find(graph);
    return (it != m_recentActiveLinks.end()) ? it->second : std::unordered_set<core::LinkId>{};
}

void GraphEvaluator::notifyDebugState() {
    if (m_debugCallback) {
        m_debugCallback(m_debugState, m_pausedGraph, m_pausedNodeId);
    }
}

void GraphEvaluator::triggerStart(const Graph& rootGraph) {
    m_currentRootGraph = &rootGraph;
    ensureTokensInitialized(rootGraph);
    for (auto& [key, scope] : m_scopes) {
        (void)key;
        scope.evaluatedPureThisTick.clear();
    }
    m_debugState = DebugState::Running;

    for (const auto& node : rootGraph.nodes()) {
        if (node.typeId == "Time:OnStart") {
            m_execQueue.push_back(PendingStep{
                PendingStep::Kind::ExecuteNode,
                &rootGraph,
                &rootGraph,
                kRootScopeKey,
                node.id,
                "",
                {},
                0,
                nullptr, 0, {}, 0
            });
        }
    }

    drainQueue(false);
}

void GraphEvaluator::enqueueNamedEvent(
    const Graph& rootGraph,
    const std::string& eventName,
    core::EntityId sourceEntity,
    const std::string& payload,
    bool publishToBus
) {
    ensureTokensInitialized(rootGraph);
    m_currentRootGraph = &rootGraph;
#if IRRCRY_HAS_EVENTS
    if (publishToBus && m_eventBus != nullptr) {
        events::NamedEventPayload event{};
        event.entity = sourceEntity.value;
        event.payloadSize = static_cast<std::uint8_t>(std::min<std::size_t>(payload.size(), sizeof(event.payload)));
        if (event.payloadSize != 0) std::copy_n(payload.data(), event.payloadSize, event.payload);
        const auto id = events::hashEvent(eventName);
        if (m_eventBus->enqueue(id, event)) ++m_pendingBusEchoes[id];
    }
#endif
    ScopeRuntimeData& rootScope = m_scopes[kRootScopeKey];
    std::unordered_set<core::NodeId> pureVisiting;

    for (const auto& node : rootGraph.nodes()) {
        if (node.typeId != "Signal:Listen" && node.typeId != "Event:OnReceive" &&
            node.typeId != "Physics:TriggerEvent" &&
            node.typeId != "2D:OnAreaEntered") {
            continue;
        }
        std::string filterName;
        if (const GraphPort* evtPort = node.findInput("EventName")) {
            filterName = resolveInputValue(rootGraph, rootGraph, kRootScopeKey, *evtPort, pureVisiting).asString();
        }
        if (!filterName.empty() && filterName != eventName) {
            continue;
        }

        if (const GraphPort* srcOut = node.findOutput("SourceEntity")) {
            rootScope.portOutputs.insert_or_assign(srcOut->id, PortValue::makeEntityId(sourceEntity));
        }
        if (const GraphPort* payOut = node.findOutput("Payload")) {
            rootScope.portOutputs.insert_or_assign(payOut->id, PortValue::makeString(payload));
        }
        if (const GraphPort* nameOut = node.findOutput("EventName")) {
            rootScope.portOutputs.insert_or_assign(nameOut->id, PortValue::makeString(eventName));
        }

        m_execQueue.push_back(PendingStep{
            PendingStep::Kind::ExecuteNode,
            &rootGraph,
            &rootGraph,
            kRootScopeKey,
            node.id,
            "",
            {},
            0,
            nullptr, 0, {}, 0
        });
    }
}

void GraphEvaluator::triggerNamedEvent(
    const Graph& rootGraph,
    const std::string& eventName,
    core::EntityId sourceEntity,
    const std::string& payload
) {
    m_currentRootGraph = &rootGraph;
    enqueueNamedEvent(rootGraph, eventName, sourceEntity, payload);
    if (m_debugState == DebugState::Paused) {
        return;
    }
    m_debugState = DebugState::Running;
    drainQueue(false);
}

void GraphEvaluator::triggerPhysicsEvent(
    const Graph& rootGraph,
    PhysicsGraphEventKind kind,
    core::EntityId entityA,
    core::EntityId entityB,
    const core::Vec3& hitPoint,
    const core::Vec3& normal
) {
    m_currentRootGraph = &rootGraph;
    ensureTokensInitialized(rootGraph);
    ScopeRuntimeData& rootScope = m_scopes[kRootScopeKey];
    std::unordered_set<core::NodeId> pureVisiting;

    std::string targetTypeId;
    switch (kind) {
        case PhysicsGraphEventKind::CollisionEnter: targetTypeId = "Physics:OnCollisionEnter"; break;
        case PhysicsGraphEventKind::CollisionExit:  targetTypeId = "Physics:OnCollisionExit"; break;
        case PhysicsGraphEventKind::TriggerEnter:   targetTypeId = "Physics:OnTriggerEnter"; break;
        case PhysicsGraphEventKind::TriggerExit:    targetTypeId = "Physics:OnTriggerExit"; break;
    }

#if IRRCRY_HAS_EVENTS
    if (m_eventBus != nullptr) {
        events::PhysicsEvent event{entityA.value, entityB.value, hitPoint.x, hitPoint.y, hitPoint.z};
        events::EventId id = events::OnCollisionEnter;
        switch (kind) {
            case PhysicsGraphEventKind::CollisionEnter: id = events::OnCollisionEnter; break;
            case PhysicsGraphEventKind::CollisionExit: id = events::OnCollisionExit; break;
            case PhysicsGraphEventKind::TriggerEnter: id = events::OnTriggerEnter; break;
            case PhysicsGraphEventKind::TriggerExit: id = events::OnTriggerExit; break;
        }
        (void)m_eventBus->enqueue(id, event);
    }
#endif

    for (const auto& node : rootGraph.nodes()) {
        if (node.typeId != targetTypeId) continue;

        if (kind == PhysicsGraphEventKind::TriggerEnter || kind == PhysicsGraphEventKind::TriggerExit) {
            core::EntityId filterTrig = node.targetEntityId;
            if (const GraphPort* filtPort = node.findInput("TriggerEntity")) {
                const core::EntityId portId = resolveInputValue(rootGraph, rootGraph, kRootScopeKey, *filtPort, pureVisiting).asEntityId();
                if (portId.isValid()) filterTrig = portId;
            }
            if (filterTrig.isValid() && filterTrig != entityA && filterTrig != entityB) {
                continue;
            }
            const core::EntityId trigOutId = (filterTrig.isValid() && filterTrig == entityB) ? entityB : entityA;
            const core::EntityId otherOutId = (trigOutId == entityA) ? entityB : entityA;
            if (const GraphPort* pTrig = node.findOutput("TriggerEntity")) {
                rootScope.portOutputs.insert_or_assign(pTrig->id, PortValue::makeEntityId(trigOutId));
            }
            if (const GraphPort* pOther = node.findOutput("OtherEntity")) {
                rootScope.portOutputs.insert_or_assign(pOther->id, PortValue::makeEntityId(otherOutId));
            }
        } else {
            core::EntityId filterEnt = node.targetEntityId;
            if (const GraphPort* filtPort = node.findInput("EntityFilter")) {
                const core::EntityId portId = resolveInputValue(rootGraph, rootGraph, kRootScopeKey, *filtPort, pureVisiting).asEntityId();
                if (portId.isValid()) filterEnt = portId;
            }
            if (filterEnt.isValid() && filterEnt != entityA && filterEnt != entityB) {
                continue;
            }
            if (const GraphPort* pA = node.findOutput("EntityA")) {
                rootScope.portOutputs.insert_or_assign(pA->id, PortValue::makeEntityId(entityA));
            }
            if (const GraphPort* pB = node.findOutput("EntityB")) {
                rootScope.portOutputs.insert_or_assign(pB->id, PortValue::makeEntityId(entityB));
            }
            if (const GraphPort* pPt = node.findOutput("HitPoint")) {
                rootScope.portOutputs.insert_or_assign(pPt->id, PortValue::makeVec3(hitPoint));
            }
            if (const GraphPort* pNrm = node.findOutput("Normal")) {
                rootScope.portOutputs.insert_or_assign(pNrm->id, PortValue::makeVec3(normal));
            }
        }

        m_execQueue.push_back(PendingStep{
            PendingStep::Kind::ExecuteNode,
            &rootGraph,
            &rootGraph,
            kRootScopeKey,
            node.id,
            "",
            {},
            0,
            nullptr, 0, {}, 0
        });
    }

    if (m_debugState == DebugState::Paused) {
        return;
    }
    m_debugState = DebugState::Running;
    drainQueue(false);
}

void GraphEvaluator::handleExternalEvent(events::EventView& view) {
#if IRRCRY_HAS_EVENTS
    if (m_currentRootGraph == nullptr) return;
    if (auto echo = m_pendingBusEchoes.find(view.header.id); echo != m_pendingBusEchoes.end() && echo->second != 0) {
        if (--echo->second == 0) m_pendingBusEchoes.erase(echo);
        return; // the graph already handled this event before it entered the shared bus
    }
    const auto publishToGraph = [&](const std::string& name, core::EntityId entity, const std::string& payload) {
        enqueueNamedEvent(*m_currentRootGraph, name, entity, payload, false);
        if (m_debugState != DebugState::Paused) { m_debugState = DebugState::Running; drainQueue(false); }
    };
    if (view.header.id == events::OnAxisChanged) {
        if (view.payload.size() != sizeof(events::AxisEvent)) return;
        events::AxisEvent axis{}; std::memcpy(&axis, view.payload.data(), sizeof(axis));
        publishToGraph("OnAxisChanged", {}, std::to_string(axis.action) + "," +
                       std::to_string(axis.x) + "," + std::to_string(axis.y));
        return;
    }
    if (view.header.id == events::OnActionPressed || view.header.id == events::OnActionReleased) {
        if (view.payload.size() != sizeof(events::ActionEvent)) return;
        events::ActionEvent action{}; std::memcpy(&action, view.payload.data(), sizeof(action));
        publishToGraph(view.header.id == events::OnActionPressed ? "OnActionPressed" : "OnActionReleased", {},
                       std::to_string(action.action) + "," + std::to_string(action.value));
        return;
    }
    if (view.header.id == events::OnCollisionEnter || view.header.id == events::OnCollisionExit ||
        view.header.id == events::OnTriggerEnter || view.header.id == events::OnTriggerExit) {
        if (view.payload.size() != sizeof(events::PhysicsEvent)) return;
        events::PhysicsEvent physics{}; std::memcpy(&physics, view.payload.data(), sizeof(physics));
        PhysicsGraphEventKind kind=PhysicsGraphEventKind::CollisionEnter;
        if(view.header.id==events::OnCollisionExit) kind=PhysicsGraphEventKind::CollisionExit;
        else if(view.header.id==events::OnTriggerEnter) kind=PhysicsGraphEventKind::TriggerEnter;
        else if(view.header.id==events::OnTriggerExit) kind=PhysicsGraphEventKind::TriggerExit;
        triggerPhysicsEvent(*m_currentRootGraph,kind,core::EntityId{physics.entityA},core::EntityId{physics.entityB},{physics.x,physics.y,physics.z});
        const char* eventName = kind==PhysicsGraphEventKind::CollisionEnter ? "OnCollisionEnter" :
                                kind==PhysicsGraphEventKind::CollisionExit ? "OnCollisionExit" :
                                kind==PhysicsGraphEventKind::TriggerEnter ? "OnTriggerEnter" : "OnTriggerExit";
        publishToGraph(eventName,core::EntityId{physics.entityA},
                       std::to_string(physics.entityB)+","+std::to_string(physics.x)+","+std::to_string(physics.y)+","+std::to_string(physics.z));
        return;
    }
    if (view.payload.size() == sizeof(events::NamedEventPayload)) {
        events::NamedEventPayload payload{}; std::memcpy(&payload,view.payload.data(),sizeof(payload));
        const std::string data(payload.payload,std::min<std::size_t>(payload.payloadSize,sizeof(payload.payload)));
        std::unordered_set<core::NodeId> pureVisiting;
        ensureTokensInitialized(*m_currentRootGraph);
        for (const auto& node : m_currentRootGraph->nodes()) {
            if (node.typeId!="Event:OnReceive" && node.typeId!="Signal:Listen" && node.typeId!="Physics:TriggerEvent" && node.typeId!="2D:OnAreaEntered") continue;
            std::string filter;
            if (const auto* port=node.findInput("EventName")) filter=resolveInputValue(*m_currentRootGraph,*m_currentRootGraph,kRootScopeKey,*port,pureVisiting).asString();
            if (!filter.empty() && events::hashEvent(filter)!=view.header.id) continue;
            publishToGraph(filter.empty()?"CustomEvent":filter,core::EntityId{payload.entity},data);
            break;
        }
    }
#else
    (void)view;
#endif
}

void GraphEvaluator::tick(const Graph& rootGraph, float deltaSec) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Graph.Evaluator.Tick");
    m_currentRootGraph = &rootGraph;
    if (m_debugState == DebugState::Paused) return;

    ensureTokensInitialized(rootGraph);
    m_deltaTime = deltaSec;
    m_elapsedTime += deltaSec;
    for (auto& [key, scope] : m_scopes) {
        (void)key;
        scope.evaluatedPureThisTick.clear();
    }
    clearRecentTrace();
    m_debugState = DebugState::Running;
    // Dispatch external input/physics/custom events at a deterministic frame sync point.
#if IRRCRY_HAS_EVENTS
    if (m_eventBus != nullptr) (void)m_eventBus->dispatchQueued();
#endif

    for (const auto& node : rootGraph.nodes()) {
        if (node.typeId == "Time:OnTick") {
            m_execQueue.push_back(PendingStep{
                PendingStep::Kind::ExecuteNode,
                &rootGraph,
                &rootGraph,
                kRootScopeKey,
                node.id,
                "",
                {},
                0,
                nullptr, 0, {}, 0
            });
        }
    }

    // Advance active Time:Delay nodes in root scope
    if (auto scopeIt = m_scopes.find(kRootScopeKey); scopeIt != m_scopes.end()) {
        for (const auto& node : rootGraph.nodes()) {
            if (node.typeId == "Time:Delay") {
                auto stIt = scopeIt->second.nodeStates.find(node.id);
                if (stIt != scopeIt->second.nodeStates.end()) {
                    auto actIt = stIt->second.bools.find("active");
                    if (actIt != stIt->second.bools.end() && actIt->second) {
                        m_execQueue.push_back(PendingStep{
                            PendingStep::Kind::ExecuteNode,
                            &rootGraph,
                            &rootGraph,
                            kRootScopeKey,
                            node.id,
                            "__tick__",
                            {},
                            0,
                            nullptr, 0, {}, 0
                        });
                    }
                }
            }
        }
    }

    drainQueue(false);
}

void GraphEvaluator::continueExecution() {
    if (m_debugState != DebugState::Paused) {
        return;
    }
    m_skipBreakpointOnceGraph = m_pausedGraph;
    m_skipBreakpointOnceNode = m_pausedNodeId;
    m_pausedGraph = nullptr;
    m_pausedNodeId = {};
    m_debugState = DebugState::Running;
    notifyDebugState();
    drainQueue(false);
}

void GraphEvaluator::stepNext() {
    if (m_execQueue.empty()) {
        return;
    }
    m_skipBreakpointOnceGraph = m_pausedGraph;
    m_skipBreakpointOnceNode = m_pausedNodeId;
    m_debugState = DebugState::Running;
    drainQueue(true);
}

void GraphEvaluator::pauseExecution() {
    if (m_debugState == DebugState::Running) {
        m_debugState = DebugState::Paused;
        if (!m_execQueue.empty()) {
            m_pausedGraph = m_execQueue.front().graph;
            m_pausedNodeId = m_execQueue.front().nodeId;
        }
        notifyDebugState();
    }
}

void GraphEvaluator::drainQueue(bool singleStepOnly) {
    while (!m_execQueue.empty()) {
        PendingStep step = m_execQueue.front();

        if (step.kind == PendingStep::Kind::CompleteModuleCall) {
            m_execQueue.pop_front();
            completeModuleCallStep(step);
            continue;
        }

        const bool shouldSkipBp =
            (step.graph == m_skipBreakpointOnceGraph && step.nodeId == m_skipBreakpointOnceNode);
        if (!shouldSkipBp && !singleStepOnly && hasBreakpoint(step.graph, step.nodeId)) {
            m_debugState = DebugState::Paused;
            m_pausedGraph = step.graph;
            m_pausedNodeId = step.nodeId;
            if (step.incomingLinkId.isValid()) {
                m_recentActiveLinks[step.graph].insert(step.incomingLinkId);
            }
            m_recentActiveNodes[step.graph].insert(step.nodeId);
            notifyDebugState();
            return;
        }

        m_execQueue.pop_front();
        m_skipBreakpointOnceGraph = nullptr;
        m_skipBreakpointOnceNode = {};

        if (step.incomingLinkId.isValid()) {
            m_recentActiveLinks[step.graph].insert(step.incomingLinkId);
        }

        executeQueuedNode(step);

        if (singleStepOnly) {
            // Skip any immediate CompleteModuleCall markers to land cleanly on next node
            while (!m_execQueue.empty() &&
                   m_execQueue.front().kind == PendingStep::Kind::CompleteModuleCall) {
                PendingStep fin = m_execQueue.front();
                m_execQueue.pop_front();
                completeModuleCallStep(fin);
            }

            if (!m_execQueue.empty()) {
                m_debugState = DebugState::Paused;
                m_pausedGraph = m_execQueue.front().graph;
                m_pausedNodeId = m_execQueue.front().nodeId;
            } else {
                m_debugState = DebugState::Paused;
                m_pausedGraph = step.graph;
                m_pausedNodeId = step.nodeId;
            }
            notifyDebugState();
            return;
        }
    }

    if (m_debugState == DebugState::Running) {
        notifyDebugState();
    }
}

void GraphEvaluator::executeQueuedNode(const PendingStep& step) {
    if (step.graph == nullptr || step.rootGraph == nullptr) {
        return;
    }
    if (step.depth >= kMaxExecDepth) {
        core::Logger::instance().warn("FlowGraph execution depth limit reached.");
        return;
    }

    const GraphNode* node = step.graph->findNode(step.nodeId);
    if (node == nullptr) {
        return;
    }

    m_recentActiveNodes[step.graph].insert(step.nodeId);

    if (node->typeId == "Module:Call") {
        executeModuleCallStep(step, *node);
        return;
    }

    const NodeDescriptor* desc = NodeRegistry::instance().findDescriptor(node->typeId);
    if (desc == nullptr || !desc->execute) {
        return;
    }

    std::vector<core::PortId> triggeredExecOutputs;
    std::unordered_set<core::NodeId> pureVisiting;
    ScopeRuntimeData& scope = m_scopes[step.scopeKey];

    NodeExecutionContext ctx{
        *node,
        m_sceneBridge,
        m_deltaTime,
        m_elapsedTime,
        step.triggeredInputPort,
        [&](const std::string& inputName) -> PortValue {
            const GraphPort* port = node->findInput(inputName);
            if (port == nullptr) return {};
            return resolveInputValue(*step.rootGraph, *step.graph, step.scopeKey, *port, pureVisiting);
        },
        [&](const std::string& outputName, const PortValue& val) {
            if (const GraphPort* outPort = node->findOutput(outputName)) {
                scope.portOutputs.insert_or_assign(outPort->id, val);
            }
        },
        [&](const std::string& execOutName) {
            if (const GraphPort* outPort = node->findOutput(execOutName)) {
                triggeredExecOutputs.push_back(outPort->id);
            }
        },
        [&](const std::string& key, float defaultVal) -> float {
            const auto& floats = scope.nodeStates[step.nodeId].floats;
            auto it = floats.find(key);
            return (it != floats.end()) ? it->second : defaultVal;
        },
        [&](const std::string& key, float val) {
            scope.nodeStates[step.nodeId].floats[key] = val;
        },
        [&](const std::string& key, bool defaultVal) -> bool {
            const auto& bools = scope.nodeStates[step.nodeId].bools;
            auto it = bools.find(key);
            return (it != bools.end()) ? it->second : defaultVal;
        },
        [&](const std::string& key, bool val) {
            scope.nodeStates[step.nodeId].bools[key] = val;
        },
        [&](core::TokenId tokId, const std::string& fallbackName) -> PortValue {
            core::TokenId resolved = tokId;
            if (!resolved.isValid() && !fallbackName.empty()) {
                if (const auto* tok = step.rootGraph->findTokenByName(fallbackName)) {
                    resolved = tok->id;
                }
            }
            return runtimeTokenValue(*step.rootGraph, resolved);
        },
        [&](core::TokenId tokId, const std::string& fallbackName, const PortValue& val) {
            core::TokenId resolved = tokId;
            if (!resolved.isValid() && !fallbackName.empty()) {
                if (const auto* tok = step.rootGraph->findTokenByName(fallbackName)) {
                    resolved = tok->id;
                }
            }
            if (const auto* tok = step.rootGraph->findToken(resolved)) {
                m_tokenValues.insert_or_assign(resolved, convertPortValue(val, tok->dataType));
            }
        },
        [&](const std::string& eventName, core::EntityId sourceEntity, const std::string& payload) {
            if (step.rootGraph != nullptr) {
                enqueueNamedEvent(*step.rootGraph, eventName, sourceEntity, payload);
            }
        }
    };

    desc->execute(ctx);

    // Push downstream Exec hops onto the front of queue in DFS order
    std::vector<PendingStep> nextSteps;
    for (const core::PortId outPortId : triggeredExecOutputs) {
        for (const auto& link : step.graph->linksForPort(outPortId)) {
            if (link.sourcePortId == outPortId) {
                const GraphPort* dstPort = step.graph->findPort(link.targetPortId);
                nextSteps.push_back(PendingStep{
                    PendingStep::Kind::ExecuteNode,
                    step.rootGraph,
                    step.graph,
                    step.scopeKey,
                    link.targetNodeId,
                    dstPort ? dstPort->name : "",
                    link.id,
                    step.depth + 1,
                    nullptr, 0, {}, 0
                });
            }
        }
    }

    for (auto it = nextSteps.rbegin(); it != nextSteps.rend(); ++it) {
        m_execQueue.push_front(*it);
    }
}

void GraphEvaluator::executeModuleCallStep(const PendingStep& step, const GraphNode& callNode) {
    const GraphModule* mod = step.rootGraph->findModule(callNode.moduleId);
    if (mod == nullptr || !mod->subGraph) {
        return;
    }

    const std::uint64_t childScopeKey = makeChildScopeKey(step.scopeKey, callNode.id);
    ScopeRuntimeData& childScope = m_scopes[childScopeKey];
    std::unordered_set<core::NodeId> pureVisiting;

    // Locate Module:Input inside sub-graph
    const GraphNode* modInputNode = nullptr;
    for (const auto& sn : mod->subGraph->nodes()) {
        if (sn.typeId == "Module:Input") {
            modInputNode = &sn;
            break;
        }
    }

    if (modInputNode != nullptr) {
        m_recentActiveNodes[mod->subGraph.get()].insert(modInputNode->id);
        for (const auto& inPort : callNode.inputs) {
            if (inPort.dataType == core::PortDataType::Exec) {
                continue;
            }
            const PortValue val = resolveInputValue(
                *step.rootGraph,
                *step.graph,
                step.scopeKey,
                inPort,
                pureVisiting
            );
            if (const GraphPort* subOut = modInputNode->findOutput(inPort.name)) {
                childScope.portOutputs.insert_or_assign(subOut->id, val);
            }
        }
    }

    // Push completion marker first (so it runs AFTER sub-graph exec finishes)
    m_execQueue.push_front(PendingStep{
        PendingStep::Kind::CompleteModuleCall,
        step.rootGraph,
        mod->subGraph.get(),
        childScopeKey,
        {},
        "",
        {},
        step.depth + 1,
        step.graph,
        step.scopeKey,
        callNode.id,
        childScopeKey
    });

    // Push sub-graph Exec steps triggered by the incoming Exec port name
    if (modInputNode != nullptr) {
        const std::string execPortName = step.triggeredInputPort.empty() ? "In" : step.triggeredInputPort;
        const GraphPort* subExecOut = modInputNode->findOutput(execPortName);
        if (subExecOut == nullptr) {
            for (const auto& p : modInputNode->outputs) {
                if (p.dataType == core::PortDataType::Exec) {
                    subExecOut = &p;
                    break;
                }
            }
        }
        if (subExecOut != nullptr) {
            std::vector<PendingStep> subSteps;
            for (const auto& link : mod->subGraph->linksForPort(subExecOut->id)) {
                if (link.sourcePortId == subExecOut->id) {
                    const GraphPort* dstPort = mod->subGraph->findPort(link.targetPortId);
                    subSteps.push_back(PendingStep{
                        PendingStep::Kind::ExecuteNode,
                        step.rootGraph,
                        mod->subGraph.get(),
                        childScopeKey,
                        link.targetNodeId,
                        dstPort ? dstPort->name : "",
                        link.id,
                        step.depth + 1,
                        nullptr, 0, {}, 0
                    });
                }
            }
            for (auto it = subSteps.rbegin(); it != subSteps.rend(); ++it) {
                m_execQueue.push_front(*it);
            }
        }
    }
}

void GraphEvaluator::completeModuleCallStep(const PendingStep& step) {
    if (step.rootGraph == nullptr || step.callerGraph == nullptr || step.graph == nullptr) {
        return;
    }

    const GraphNode* callNode = step.callerGraph->findNode(step.callerNodeId);
    if (callNode == nullptr) {
        return;
    }

    const GraphNode* modOutputNode = nullptr;
    for (const auto& sn : step.graph->nodes()) {
        if (sn.typeId == "Module:Output") {
            modOutputNode = &sn;
            break;
        }
    }

    ScopeRuntimeData& callerScope = m_scopes[step.callerScopeKey];
    std::unordered_set<core::NodeId> pureVisiting;

    if (modOutputNode != nullptr) {
        m_recentActiveNodes[step.graph].insert(modOutputNode->id);
        for (const auto& modInPort : modOutputNode->inputs) {
            if (modInPort.dataType == core::PortDataType::Exec) {
                continue;
            }
            const PortValue val = resolveInputValue(
                *step.rootGraph,
                *step.graph,
                step.childScopeKey,
                modInPort,
                pureVisiting
            );
            if (const GraphPort* callOut = callNode->findOutput(modInPort.name)) {
                callerScope.portOutputs.insert_or_assign(callOut->id, val);
            }
        }
    }

    // Trigger caller Exec outputs
    std::vector<PendingStep> afterSteps;
    for (const auto& callOut : callNode->outputs) {
        if (callOut.dataType != core::PortDataType::Exec) {
            continue;
        }
        for (const auto& link : step.callerGraph->linksForPort(callOut.id)) {
            if (link.sourcePortId == callOut.id) {
                const GraphPort* dstPort = step.callerGraph->findPort(link.targetPortId);
                afterSteps.push_back(PendingStep{
                    PendingStep::Kind::ExecuteNode,
                    step.rootGraph,
                    step.callerGraph,
                    step.callerScopeKey,
                    link.targetNodeId,
                    dstPort ? dstPort->name : "",
                    link.id,
                    step.depth,
                    nullptr, 0, {}, 0
                });
            }
        }
    }

    for (auto it = afterSteps.rbegin(); it != afterSteps.rend(); ++it) {
        m_execQueue.push_front(*it);
    }
}

PortValue GraphEvaluator::resolveInputValue(
    const Graph& rootGraph,
    const Graph& graph,
    std::uint64_t scopeKey,
    const GraphPort& inputPort,
    std::unordered_set<core::NodeId>& pureVisiting
) {
    const auto linkOpt = graph.incomingLinkForPort(inputPort.id);
    if (!linkOpt) {
        return inputPort.defaultValue;
    }

    m_recentActiveLinks[&graph].insert(linkOpt->id);

    const GraphNode* srcNode = graph.findNode(linkOpt->sourceNodeId);
    if (srcNode != nullptr) {
        if (srcNode->typeId == "Module:Call") {
            evaluatePureModuleCall(rootGraph, graph, scopeKey, *srcNode);
        } else if (const NodeDescriptor* srcDesc = NodeRegistry::instance().findDescriptor(srcNode->typeId)) {
            if (srcDesc->isPureDataNode && !m_scopes[scopeKey].evaluatedPureThisTick.contains(srcNode->id)) {
                evaluatePureNode(rootGraph, graph, scopeKey, srcNode->id, pureVisiting);
            }
        }
    }

    const ScopeRuntimeData& scope = m_scopes[scopeKey];
    if (auto outIt = scope.portOutputs.find(linkOpt->sourcePortId); outIt != scope.portOutputs.end()) {
        return convertPortValue(outIt->second, inputPort.dataType);
    }

    if (const GraphPort* srcPort = graph.findPort(linkOpt->sourcePortId)) {
        return convertPortValue(srcPort->defaultValue, inputPort.dataType);
    }

    return inputPort.defaultValue;
}

void GraphEvaluator::evaluatePureNode(
    const Graph& rootGraph,
    const Graph& graph,
    std::uint64_t scopeKey,
    core::NodeId nodeId,
    std::unordered_set<core::NodeId>& pureVisiting
) {
    if (pureVisiting.contains(nodeId)) {
        return;
    }

    const GraphNode* node = graph.findNode(nodeId);
    if (node == nullptr) {
        return;
    }

    const NodeDescriptor* desc = NodeRegistry::instance().findDescriptor(node->typeId);
    if (desc == nullptr || !desc->execute) {
        return;
    }

    pureVisiting.insert(nodeId);
    m_recentActiveNodes[&graph].insert(nodeId);
    ScopeRuntimeData& scope = m_scopes[scopeKey];

    NodeExecutionContext ctx{
        *node,
        m_sceneBridge,
        m_deltaTime,
        m_elapsedTime,
        "",
        [&](const std::string& inputName) -> PortValue {
            const GraphPort* port = node->findInput(inputName);
            if (port == nullptr) return {};
            return resolveInputValue(rootGraph, graph, scopeKey, *port, pureVisiting);
        },
        [&](const std::string& outputName, const PortValue& val) {
            if (const GraphPort* outPort = node->findOutput(outputName)) {
                scope.portOutputs.insert_or_assign(outPort->id, val);
            }
        },
        [](const std::string&) {},
        [&](const std::string& key, float defaultVal) -> float {
            const auto& floats = scope.nodeStates[nodeId].floats;
            auto it = floats.find(key);
            return (it != floats.end()) ? it->second : defaultVal;
        },
        [&](const std::string& key, float val) {
            scope.nodeStates[nodeId].floats[key] = val;
        },
        [&](const std::string& key, bool defaultVal) -> bool {
            const auto& bools = scope.nodeStates[nodeId].bools;
            auto it = bools.find(key);
            return (it != bools.end()) ? it->second : defaultVal;
        },
        [&](const std::string& key, bool val) {
            scope.nodeStates[nodeId].bools[key] = val;
        },
        [&](core::TokenId tokId, const std::string& fallbackName) -> PortValue {
            core::TokenId resolved = tokId;
            if (!resolved.isValid() && !fallbackName.empty()) {
                if (const auto* tok = rootGraph.findTokenByName(fallbackName)) {
                    resolved = tok->id;
                }
            }
            return runtimeTokenValue(rootGraph, resolved);
        },
        [&](core::TokenId tokId, const std::string& fallbackName, const PortValue& val) {
            core::TokenId resolved = tokId;
            if (!resolved.isValid() && !fallbackName.empty()) {
                if (const auto* tok = rootGraph.findTokenByName(fallbackName)) {
                    resolved = tok->id;
                }
            }
            if (const auto* tok = rootGraph.findToken(resolved)) {
                m_tokenValues.insert_or_assign(resolved, convertPortValue(val, tok->dataType));
            }
        },
        [](const std::string&, core::EntityId, const std::string&) {}
    };

    desc->execute(ctx);
    pureVisiting.erase(nodeId);
    scope.evaluatedPureThisTick.insert(nodeId);
}

void GraphEvaluator::evaluatePureModuleCall(
    const Graph& rootGraph,
    const Graph& callerGraph,
    std::uint64_t callerScopeKey,
    const GraphNode& callNode
) {
    const GraphModule* mod = rootGraph.findModule(callNode.moduleId);
    if (mod == nullptr || !mod->subGraph) {
        return;
    }

    const std::uint64_t childScopeKey = makeChildScopeKey(callerScopeKey, callNode.id);
    ScopeRuntimeData& childScope = m_scopes[childScopeKey];
    ScopeRuntimeData& callerScope = m_scopes[callerScopeKey];
    childScope.evaluatedPureThisTick.clear();

    std::unordered_set<core::NodeId> pureVisiting;
    const GraphNode* modInputNode = nullptr;
    const GraphNode* modOutputNode = nullptr;
    for (const auto& sn : mod->subGraph->nodes()) {
        if (sn.typeId == "Module:Input") modInputNode = &sn;
        else if (sn.typeId == "Module:Output") modOutputNode = &sn;
    }

    if (modInputNode != nullptr) {
        for (const auto& inPort : callNode.inputs) {
            if (inPort.dataType == core::PortDataType::Exec) continue;
            const PortValue val = resolveInputValue(rootGraph, callerGraph, callerScopeKey, inPort, pureVisiting);
            if (const GraphPort* subOut = modInputNode->findOutput(inPort.name)) {
                childScope.portOutputs.insert_or_assign(subOut->id, val);
            }
        }
    }

    if (modOutputNode != nullptr) {
        for (const auto& outPortInMod : modOutputNode->inputs) {
            if (outPortInMod.dataType == core::PortDataType::Exec) continue;
            const PortValue val = resolveInputValue(
                rootGraph,
                *mod->subGraph,
                childScopeKey,
                outPortInMod,
                pureVisiting
            );
            if (const GraphPort* callOut = callNode.findOutput(outPortInMod.name)) {
                callerScope.portOutputs.insert_or_assign(callOut->id, val);
            }
        }
    }
}

} // namespace irrcry::graph
