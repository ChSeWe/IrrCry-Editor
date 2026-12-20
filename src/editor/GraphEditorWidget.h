#pragma once

#include "core/SceneBridge.h"
#include "core/Types.h"
#include "graph/GraphEvaluator.h"
#include "graph/GraphModel.h"

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QTimer>
#include <QWidget>

#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class QGraphicsPathItem;
class QLabel;
class QListWidget;
class QPushButton;

namespace irrcry::editor {

class GraphEdgeItem;
class GraphNodeItem;
class GraphPortItem;

/**
 * @brief QGraphicsScene managing visual GraphNodeItem and GraphEdgeItem synchronization
 *        against the currently viewed graph::Graph (root or GraphModule sub-graph).
 */
class GraphEditorScene final : public QGraphicsScene {
    Q_OBJECT

public:
    explicit GraphEditorScene(graph::Graph* graphModel, QObject* parent = nullptr);
    ~GraphEditorScene() override;

    void setGraphModel(graph::Graph* graphModel);
    void rebuildFromModel();
    void notifyNodeMoved(core::NodeId nodeId, const QPointF& newPos);

    [[nodiscard]] GraphNodeItem* findNodeItem(core::NodeId nodeId) const;
    [[nodiscard]] GraphPortItem* findPortItem(core::PortId portId) const;
    [[nodiscard]] GraphEdgeItem* findEdgeItem(core::LinkId linkId) const;

    void updateDebugVisuals(
        const std::unordered_set<core::NodeId>& activeNodes,
        const std::unordered_set<core::LinkId>& activeLinks,
        const std::unordered_set<core::NodeId>& breakpoints,
        core::NodeId pausedNodeId
    );

    [[nodiscard]] graph::Graph* graphModel() const noexcept { return m_graph; }

signals:
    void sceneAboutToRebuild();

private:
    void clearSceneSafely();
    void refreshPortConnectedStates();

    graph::Graph* m_graph{nullptr};
    bool m_rebuilding{false};
    std::unordered_map<core::NodeId, GraphNodeItem*> m_nodeItems;
    std::unordered_map<core::PortId, GraphPortItem*> m_portItems;
    std::unordered_map<core::LinkId, GraphEdgeItem*> m_edgeItems;
    std::unordered_map<core::NodeId, std::vector<GraphEdgeItem*>> m_edgesByNode;
};

/**
 * @brief Interactive QGraphicsView canvas with panning, cursor-centered zoom,
 *        rubber-band selection, wire dragging, searchable node context menu,
 *        breakpoint toggling (F9), module dive-in, and Copy/Paste.
 */
class GraphGraphicsView final : public QGraphicsView {
    Q_OBJECT

public:
    explicit GraphGraphicsView(GraphEditorScene* scene, QWidget* parent = nullptr);

    void copySelectionToClipboard();
    void pasteFromClipboard();
    void deleteSelection();
    [[nodiscard]] std::vector<core::NodeId> selectedNodeIds() const;

signals:
    void graphModified();
    void toggleBreakpointRequested(irrcry::core::NodeId nodeId);
    void openModuleRequested(irrcry::core::ModuleId moduleId);
    void stepRequested();
    void continueRequested();

protected:
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void startWireDrag(GraphPortItem* startPort, const QPointF& scenePos);
    void updateWireDrag(const QPointF& scenePos);
    void finishWireDrag(const QPointF& scenePos);
    void cancelWireDrag();
    void showSearchableNodeMenu(const QPoint& globalPos, const QPointF& scenePos);
    void showNodeContextMenu(GraphNodeItem* nodeItem, const QPoint& globalPos);
    void editPortDefaultValue(GraphPortItem* portItem);

    GraphEditorScene* m_graphScene{nullptr};

    bool m_panning{false};
    bool m_spaceDown{false};
    QPoint m_lastPanPos;

    GraphPortItem* m_dragStartPort{nullptr};
    core::PortId m_dragStartPortId;
    QGraphicsPathItem* m_previewWire{nullptr};
};

/**
 * @brief Complete CE 5.7.1 Flow Graph Editor widget integrating GraphCore,
 *        Graph Modules, Graph Tokens, Live-Debugger (Breakpoints, Step, Continue),
 *        XML Save/Load, Entity binding, and Simulation controls.
 */
class GraphEditorWidget final : public QWidget {
    Q_OBJECT

public:
    explicit GraphEditorWidget(
        core::ISceneBridge* sceneBridge,
        QWidget* parent = nullptr
    );
    ~GraphEditorWidget() override;

    void setSelectedSceneEntity(core::EntityId entityId);
    void setEventBus(events::EventBus* eventBus) noexcept { m_evaluator.setEventBus(eventBus ? eventBus : &m_eventBus); }
    [[nodiscard]] events::EventBus& eventBus() noexcept { return m_eventBus; }
    void populateDemoGraph(core::EntityId defaultEntityId);
    void tickSimulation(float deltaSec);
    void loadXmlFile(const QString& filePath);
    /** Adds a persistent, typed node for a newly-created .eclass definition. */
    core::NodeId addScriptClassNode(const std::string& classGuid, const std::string& className,
                                    const std::vector<std::pair<std::string, core::PortDataType>>& fields);
    void triggerNamedEvent(
        const std::string& eventName,
        core::EntityId sourceEntity = {},
        const std::string& payload = {}
    );
    void triggerPhysicsEvent(
        graph::GraphEvaluator::PhysicsGraphEventKind kind,
        core::EntityId entityA,
        core::EntityId entityB,
        const core::Vec3& hitPoint = {},
        const core::Vec3& normal = {0.0f, 1.0f, 0.0f}
    );

    [[nodiscard]] bool isSimulationRunning() const noexcept { return m_simRunning; }

signals:
    void simulationMutatedScene();
    void simulationTicked(float deltaSec);
    void simulationStateChanged(bool running);

public slots:
    void startSimulation();
    void stopSimulation();
    void continueDebugger();
    void stepDebugger();
    void toggleSelectedBreakpoints();

private slots:
    void onSaveXmlClicked();
    void onLoadXmlClicked();
    void onApplySubstitutionsClicked();
    void onAssignEntityClicked();
    void onDemoGraphClicked();

    void onAddTokenClicked();
    void onSpawnTokenGetClicked();
    void onSpawnTokenSetClicked();
    void onDeleteTokenClicked();

    void onAddModuleClicked();
    void onCollapseToModuleClicked();
    void onSpawnModuleCallClicked();
    void onOpenSelectedModule();
    void onBackToRootClicked();

    void onToggleBreakpointForNode(core::NodeId nodeId);
    void onOpenModuleById(core::ModuleId moduleId);

private:
    void switchActiveGraph(graph::Graph* targetGraph, const QString& breadcrumb);
    void refreshTokensAndModulesLists();
    void refreshDebuggerUi();
    void onDebugStateChanged(graph::DebugState state, const graph::Graph* pausedGraph, core::NodeId pausedNodeId);

    core::ISceneBridge* m_sceneBridge{nullptr};
    core::EntityId m_selectedSceneEntity;

    graph::Graph m_rootGraph;
    graph::Graph* m_activeGraph{nullptr};
    core::ModuleId m_activeModuleId;
    events::EventBus m_eventBus;
    graph::GraphEvaluator m_evaluator;

    GraphEditorScene* m_scene{nullptr};
    GraphGraphicsView* m_view{nullptr};

    QLabel* m_breadcrumbLabel{nullptr};
    QPushButton* m_backRootButton{nullptr};

    QPushButton* m_runButton{nullptr};
    QPushButton* m_continueButton{nullptr};
    QPushButton* m_stepButton{nullptr};
    QPushButton* m_stopButton{nullptr};
    QPushButton* m_breakpointButton{nullptr};
    QLabel* m_debugStatusLabel{nullptr};
    QPushButton* m_bindEntityButton{nullptr};

    QListWidget* m_tokensList{nullptr};
    QListWidget* m_modulesList{nullptr};

    QTimer m_simTimer;
    bool m_simRunning{false};
};

} // namespace irrcry::editor
