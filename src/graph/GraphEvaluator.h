#pragma once

#include "core/SceneBridge.h"
#include "core/Types.h"
#include "graph/GraphModel.h"
#include "events/EventBus.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace irrcry::graph {

enum class DebugState : std::uint8_t {
    Idle = 0,
    Running,
    Paused
};

/**
 * @brief Qt-free FlowGraph runtime evaluator & Live-Debugger supporting:
 *        - Event-driven Exec queues & lazy pure-node pull evaluation
 *        - Graph Tokens (named runtime variables)
 *        - Graph Modules (reusable sub-graphs with scoped instance state)
 *        - Live-Debugger (Breakpoints, Step, Continue, per-graph active trace)
 */
class GraphEvaluator final {
public:
    using DebugCallback = std::function<void(DebugState state, const Graph* pausedGraph, core::NodeId pausedNodeId)>;

    explicit GraphEvaluator(core::ISceneBridge* sceneBridge = nullptr);

    void setSceneBridge(core::ISceneBridge* sceneBridge) noexcept { m_sceneBridge = sceneBridge; }
    void setEventBus(events::EventBus* eventBus);
    ~GraphEvaluator();
    void setDebugCallback(DebugCallback callback) { m_debugCallback = std::move(callback); }

    void reset(const Graph* rootGraph = nullptr);
    void triggerStart(const Graph& rootGraph);
    void triggerNamedEvent(
        const Graph& rootGraph,
        const std::string& eventName,
        core::EntityId sourceEntity = {},
        const std::string& payload = {}
    );
    enum class PhysicsGraphEventKind : std::uint8_t {
        CollisionEnter = 0,
        CollisionExit,
        TriggerEnter,
        TriggerExit
    };

    void triggerPhysicsEvent(
        const Graph& rootGraph,
        PhysicsGraphEventKind kind,
        core::EntityId entityA,
        core::EntityId entityB,
        const core::Vec3& hitPoint = {},
        const core::Vec3& normal = {0.0f, 1.0f, 0.0f}
    );
    void tick(const Graph& rootGraph, float deltaSec);

    // --- Live Debugger Controls ---
    void toggleBreakpoint(const Graph* graph, core::NodeId nodeId);
    void setBreakpoint(const Graph* graph, core::NodeId nodeId, bool enabled);
    [[nodiscard]] bool hasBreakpoint(const Graph* graph, core::NodeId nodeId) const;
    [[nodiscard]] std::unordered_set<core::NodeId> breakpointsForGraph(const Graph* graph) const;

    void continueExecution();
    void stepNext();
    void pauseExecution();

    [[nodiscard]] DebugState debugState() const noexcept { return m_debugState; }
    [[nodiscard]] const Graph* pausedGraph() const noexcept { return m_pausedGraph; }
    [[nodiscard]] core::NodeId pausedNodeId() const noexcept { return m_pausedNodeId; }

    [[nodiscard]] float elapsedTime() const noexcept { return m_elapsedTime; }
    [[nodiscard]] PortValue runtimeTokenValue(const Graph& rootGraph, core::TokenId tokenId) const;

    [[nodiscard]] std::unordered_set<core::NodeId> recentActiveNodes(const Graph* graph) const;
    [[nodiscard]] std::unordered_set<core::LinkId> recentActiveLinks(const Graph* graph) const;
    void clearRecentTrace();

private:
    struct NodeRuntimeState {
        std::unordered_map<std::string, float> floats;
        std::unordered_map<std::string, bool> bools;
    };

    struct ScopeRuntimeData {
        std::unordered_map<core::PortId, PortValue> portOutputs;
        std::unordered_map<core::NodeId, NodeRuntimeState> nodeStates;
        std::unordered_set<core::NodeId> evaluatedPureThisTick;
    };

    struct PendingStep {
        enum class Kind : std::uint8_t {
            ExecuteNode = 0,
            CompleteModuleCall
        };
        Kind kind{Kind::ExecuteNode};
        const Graph* rootGraph{nullptr};
        const Graph* graph{nullptr};
        std::uint64_t scopeKey{0};
        core::NodeId nodeId;
        std::string triggeredInputPort;
        core::LinkId incomingLinkId;
        int depth{0};

        // For CompleteModuleCall
        const Graph* callerGraph{nullptr};
        std::uint64_t callerScopeKey{0};
        core::NodeId callerNodeId;
        std::uint64_t childScopeKey{0};
    };

    void ensureTokensInitialized(const Graph& rootGraph);
    void enqueueNamedEvent(
        const Graph& rootGraph,
        const std::string& eventName,
        core::EntityId sourceEntity,
        const std::string& payload,
        bool publishToBus = true
    );
    void handleExternalEvent(events::EventView& view);
    void drainQueue(bool singleStepOnly);
    void executeQueuedNode(const PendingStep& step);
    void executeModuleCallStep(const PendingStep& step, const GraphNode& callNode);
    void completeModuleCallStep(const PendingStep& step);

    PortValue resolveInputValue(
        const Graph& rootGraph,
        const Graph& graph,
        std::uint64_t scopeKey,
        const GraphPort& inputPort,
        std::unordered_set<core::NodeId>& pureVisiting
    );

    void evaluatePureNode(
        const Graph& rootGraph,
        const Graph& graph,
        std::uint64_t scopeKey,
        core::NodeId nodeId,
        std::unordered_set<core::NodeId>& pureVisiting
    );

    void evaluatePureModuleCall(
        const Graph& rootGraph,
        const Graph& callerGraph,
        std::uint64_t callerScopeKey,
        const GraphNode& callNode
    );

    [[nodiscard]] std::uint64_t makeChildScopeKey(std::uint64_t parentScope, core::NodeId callNodeId) const noexcept;
    void notifyDebugState();

    core::ISceneBridge* m_sceneBridge{nullptr};
    events::EventBus* m_eventBus{nullptr};
    events::EventBus::Token m_eventBusToken{};
    const Graph* m_currentRootGraph{};
    std::unordered_map<events::EventId, std::size_t> m_pendingBusEchoes;
    DebugCallback m_debugCallback;

    float m_deltaTime{0.0f};
    float m_elapsedTime{0.0f};

    DebugState m_debugState{DebugState::Idle};
    const Graph* m_pausedGraph{nullptr};
    core::NodeId m_pausedNodeId;
    core::NodeId m_skipBreakpointOnceNode;
    const Graph* m_skipBreakpointOnceGraph{nullptr};

    bool m_tokensInitialized{false};
    std::unordered_map<core::TokenId, PortValue> m_tokenValues;
    std::unordered_map<std::uint64_t, ScopeRuntimeData> m_scopes;
    std::deque<PendingStep> m_execQueue;

    std::unordered_map<const Graph*, std::unordered_set<core::NodeId>> m_breakpoints;
    std::unordered_map<const Graph*, std::unordered_set<core::NodeId>> m_recentActiveNodes;
    std::unordered_map<const Graph*, std::unordered_set<core::LinkId>> m_recentActiveLinks;
};

} // namespace irrcry::graph
