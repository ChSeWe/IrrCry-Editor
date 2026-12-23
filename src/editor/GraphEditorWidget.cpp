#include "editor/GraphEditorWidget.h"
#include "core/Logger.h"
#include "editor/GraphItems.h"
#include "editor/EditorIconCatalog.h"
#include "graph/GraphSerializer.h"
#include "graph/NodeRegistry.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFocusEvent>
#include <QFormLayout>
#include <QGraphicsPathItem>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSize>
#include <QSplitter>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace irrcry::editor {

// =============================================================================
// GraphEditorScene
// =============================================================================
GraphEditorScene::GraphEditorScene(graph::Graph* graphModel, QObject* parent)
    : QGraphicsScene(parent)
    , m_graph(graphModel) {
    setSceneRect(-4000.0, -4000.0, 8000.0, 8000.0);
    setItemIndexMethod(QGraphicsScene::BspTreeIndex);
}

GraphEditorScene::~GraphEditorScene() {
    clearSceneSafely();
}

void GraphEditorScene::clearSceneSafely() {
    emit sceneAboutToRebuild();
    m_rebuilding = true;
    m_nodeItems.clear();
    m_portItems.clear();
    m_edgeItems.clear();
    m_edgesByNode.clear();
    clear();
    m_rebuilding = false;
}

void GraphEditorScene::setGraphModel(graph::Graph* graphModel) {
    m_graph = graphModel;
    rebuildFromModel();
}

void GraphEditorScene::rebuildFromModel() {
    clearSceneSafely();

    if (m_graph == nullptr) {
        return;
    }

    for (const auto& node : m_graph->nodes()) {
        auto* item = new GraphNodeItem(node, this);
        addItem(item);
        m_nodeItems.emplace(node.id, item);
        for (GraphPortItem* port : item->inputPorts()) {
            if (port != nullptr) m_portItems.emplace(port->portId(), port);
        }
        for (GraphPortItem* port : item->outputPorts()) {
            if (port != nullptr) m_portItems.emplace(port->portId(), port);
        }
    }

    for (const auto& link : m_graph->links()) {
        GraphPortItem* srcPort = findPortItem(link.sourcePortId);
        GraphPortItem* dstPort = findPortItem(link.targetPortId);
        if (srcPort != nullptr && dstPort != nullptr) {
            auto* edge = new GraphEdgeItem(link.id, srcPort, dstPort);
            addItem(edge);
            m_edgeItems.emplace(link.id, edge);
            m_edgesByNode[srcPort->nodeId()].push_back(edge);
            if (dstPort->nodeId() != srcPort->nodeId()) {
                m_edgesByNode[dstPort->nodeId()].push_back(edge);
            }
        }
    }

    refreshPortConnectedStates();
}

void GraphEditorScene::notifyNodeMoved(core::NodeId nodeId, const QPointF& newPos) {
    if (m_rebuilding) {
        return;
    }
    if (m_graph != nullptr) {
        if (auto* node = m_graph->findNode(nodeId)) {
            node->posX = static_cast<float>(newPos.x());
            node->posY = static_cast<float>(newPos.y());
        }
    }
    const auto incident = m_edgesByNode.find(nodeId);
    if (incident == m_edgesByNode.end()) return;
    for (GraphEdgeItem* edge : incident->second) {
        if (edge != nullptr && edge->scene() == this) {
            edge->updateGeometry();
        }
    }
}

GraphNodeItem* GraphEditorScene::findNodeItem(core::NodeId nodeId) const {
    auto it = m_nodeItems.find(nodeId);
    return (it != m_nodeItems.end()) ? it->second : nullptr;
}

GraphPortItem* GraphEditorScene::findPortItem(core::PortId portId) const {
    const auto it = m_portItems.find(portId);
    return (it != m_portItems.end()) ? it->second : nullptr;
}

GraphEdgeItem* GraphEditorScene::findEdgeItem(core::LinkId linkId) const {
    auto it = m_edgeItems.find(linkId);
    return (it != m_edgeItems.end()) ? it->second : nullptr;
}

void GraphEditorScene::refreshPortConnectedStates() {
    if (m_graph == nullptr) return;

    // Build the connected-port set once. Calling Graph::linksForPort for every
    // port rescans the complete link array and allocates a temporary vector,
    // which becomes quadratic for large visual graphs.
    std::unordered_set<core::PortId> connectedPorts;
    connectedPorts.reserve(m_graph->links().size() * 2u);
    for (const auto& link : m_graph->links()) {
        connectedPorts.insert(link.sourcePortId);
        connectedPorts.insert(link.targetPortId);
    }

    for (const auto& [nodeId, nodeItem] : m_nodeItems) {
        (void)nodeId;
        if (nodeItem == nullptr) continue;
        for (GraphPortItem* portItem : nodeItem->inputPorts()) {
            if (portItem != nullptr) portItem->setConnected(connectedPorts.contains(portItem->portId()));
        }
        for (GraphPortItem* portItem : nodeItem->outputPorts()) {
            if (portItem != nullptr) portItem->setConnected(connectedPorts.contains(portItem->portId()));
        }
    }
}

void GraphEditorScene::updateDebugVisuals(
    const std::unordered_set<core::NodeId>& activeNodes,
    const std::unordered_set<core::LinkId>& activeLinks,
    const std::unordered_set<core::NodeId>& breakpoints,
    core::NodeId pausedNodeId
) {
    for (const auto& [id, item] : m_nodeItems) {
        if (item == nullptr) continue;
        item->setActiveHighlight(activeNodes.contains(id));
        item->setHasBreakpoint(breakpoints.contains(id));
        item->setPausedHere(pausedNodeId.isValid() && id == pausedNodeId);
    }
    for (const auto& [id, item] : m_edgeItems) {
        if (item != nullptr) {
            item->setActiveHighlight(activeLinks.contains(id));
        }
    }
}

// =============================================================================
// GraphGraphicsView
// =============================================================================
GraphGraphicsView::GraphGraphicsView(GraphEditorScene* scene, QWidget* parent)
    : QGraphicsView(scene, parent)
    , m_graphScene(scene) {
    // Favor predictable raster cost on older integrated GPUs. Smooth edges can be
    // enabled by a future user preference; the default graph stays crisp and cheap.
    setRenderHint(QPainter::Antialiasing, false);
    setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
    setCacheMode(QGraphicsView::CacheBackground);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setDragMode(QGraphicsView::RubberBandDrag);
    setFocusPolicy(Qt::StrongFocus);
    if (m_graphScene != nullptr) {
        connect(m_graphScene, &GraphEditorScene::sceneAboutToRebuild, this, &GraphGraphicsView::cancelWireDrag);
    }
}

std::vector<core::NodeId> GraphGraphicsView::selectedNodeIds() const {
    std::vector<core::NodeId> ids;
    if (m_graphScene == nullptr) return ids;
    for (QGraphicsItem* item : m_graphScene->selectedItems()) {
        if (item != nullptr && item->type() == GraphNodeItem::Type) {
            ids.push_back(static_cast<GraphNodeItem*>(item)->nodeId());
        }
    }
    return ids;
}

void GraphGraphicsView::drawBackground(QPainter* painter, const QRectF& rect) {
    if (painter == nullptr) {
        return;
    }
    painter->fillRect(rect, QColor(25, 28, 33));

    constexpr qreal kMinorStep = 24.0;
    constexpr qreal kMajorStep = 120.0;

    const qreal left = std::floor(rect.left() / kMinorStep) * kMinorStep;
    const qreal top = std::floor(rect.top() / kMinorStep) * kMinorStep;

    QPen minorPen(QColor(34, 38, 44), 1.0);
    QPen majorPen(QColor(46, 51, 59), 1.2);

    painter->setPen(minorPen);
    for (qreal x = left; x <= rect.right(); x += kMinorStep) {
        if (std::fmod(std::abs(x), kMajorStep) > 0.5) {
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
    }
    for (qreal y = top; y <= rect.bottom(); y += kMinorStep) {
        if (std::fmod(std::abs(y), kMajorStep) > 0.5) {
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    }

    painter->setPen(majorPen);
    const qreal majorLeft = std::floor(rect.left() / kMajorStep) * kMajorStep;
    const qreal majorTop = std::floor(rect.top() / kMajorStep) * kMajorStep;
    for (qreal x = majorLeft; x <= rect.right(); x += kMajorStep) {
        painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    }
    for (qreal y = majorTop; y <= rect.bottom(); y += kMajorStep) {
        painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
}

void GraphGraphicsView::mousePressEvent(QMouseEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (event->button() == Qt::MiddleButton ||
        (event->button() == Qt::LeftButton && m_spaceDown)) {
        m_panning = true;
        m_lastPanPos = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        const QList<QGraphicsItem*> hitItems = items(event->pos());
        for (QGraphicsItem* hit : hitItems) {
            if (hit != nullptr && hit->type() == GraphPortItem::Type) {
                auto* portItem = static_cast<GraphPortItem*>(hit);
                startWireDrag(portItem, mapToScene(event->pos()));
                event->accept();
                return;
            }
        }
    }

    QGraphicsView::mousePressEvent(event);
}

void GraphGraphicsView::mouseMoveEvent(QMouseEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (m_panning) {
        const QPoint delta = event->pos() - m_lastPanPos;
        m_lastPanPos = event->pos();
        if (auto* hBar = horizontalScrollBar()) {
            hBar->setValue(hBar->value() - delta.x());
        }
        if (auto* vBar = verticalScrollBar()) {
            vBar->setValue(vBar->value() - delta.y());
        }
        event->accept();
        return;
    }

    if (m_dragStartPortId.isValid()) {
        updateWireDrag(mapToScene(event->pos()));
        event->accept();
        return;
    }

    QGraphicsView::mouseMoveEvent(event);
}

void GraphGraphicsView::mouseReleaseEvent(QMouseEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (m_panning && (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)) {
        m_panning = false;
        setCursor(m_spaceDown ? Qt::OpenHandCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }

    if (m_dragStartPortId.isValid() && event->button() == Qt::LeftButton) {
        finishWireDrag(mapToScene(event->pos()));
        event->accept();
        return;
    }

    QGraphicsView::mouseReleaseEvent(event);
}

void GraphGraphicsView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (event->button() == Qt::LeftButton) {
        for (QGraphicsItem* hit : items(event->pos())) {
            if (hit == nullptr) continue;
            if (hit->type() == GraphPortItem::Type) {
                auto* portItem = static_cast<GraphPortItem*>(hit);
                if (portItem->direction() == core::PortDirection::Input &&
                    portItem->dataType() != core::PortDataType::Exec) {
                    editPortDefaultValue(portItem);
                    event->accept();
                    return;
                }
            } else if (hit->type() == GraphNodeItem::Type) {
                auto* nodeItem = static_cast<GraphNodeItem*>(hit);
                if (nodeItem->moduleId().isValid()) {
                    emit openModuleRequested(nodeItem->moduleId());
                    event->accept();
                    return;
                }
            }
        }
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void GraphGraphicsView::wheelEvent(QWheelEvent* event) {
    if (event == nullptr) {
        return;
    }
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        return;
    }

    const qreal currentScale = transform().m11();
    const qreal factor = (delta > 0) ? 1.15 : (1.0 / 1.15);
    const qreal nextScale = currentScale * factor;

    if (nextScale >= 0.2 && nextScale <= 2.5) {
        scale(factor, factor);
    }
    event->accept();
}

void GraphGraphicsView::keyPressEvent(QKeyEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceDown = true;
        if (!m_panning) {
            setCursor(Qt::OpenHandCursor);
        }
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_F9 && !event->isAutoRepeat()) {
        for (const core::NodeId id : selectedNodeIds()) {
            emit toggleBreakpointRequested(id);
        }
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_F10 && !event->isAutoRepeat()) {
        emit stepRequested();
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_F5 && !event->isAutoRepeat()) {
        emit continueRequested();
        event->accept();
        return;
    }

    if (event->matches(QKeySequence::Copy)) {
        copySelectionToClipboard();
        event->accept();
        return;
    }

    if (event->matches(QKeySequence::Paste)) {
        pasteFromClipboard();
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        deleteSelection();
        event->accept();
        return;
    }

    QGraphicsView::keyPressEvent(event);
}

void GraphGraphicsView::keyReleaseEvent(QKeyEvent* event) {
    if (event == nullptr) {
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceDown = false;
        if (!m_panning) {
            setCursor(Qt::ArrowCursor);
        }
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

void GraphGraphicsView::focusOutEvent(QFocusEvent* event) {
    m_panning = false;
    m_spaceDown = false;
    unsetCursor();
    cancelWireDrag();
    QGraphicsView::focusOutEvent(event);
}

void GraphGraphicsView::contextMenuEvent(QContextMenuEvent* event) {
    if (event == nullptr) {
        return;
    }
    const QList<QGraphicsItem*> hitItems = items(event->pos());
    for (QGraphicsItem* hit : hitItems) {
        if (hit != nullptr && hit->type() == GraphNodeItem::Type) {
            showNodeContextMenu(static_cast<GraphNodeItem*>(hit), event->globalPos());
            event->accept();
            return;
        }
    }

    showSearchableNodeMenu(event->globalPos(), mapToScene(event->pos()));
    event->accept();
}

void GraphGraphicsView::showNodeContextMenu(GraphNodeItem* nodeItem, const QPoint& globalPos) {
    if (nodeItem == nullptr || m_graphScene == nullptr) {
        return;
    }
    const core::NodeId nodeId = nodeItem->nodeId();
    const core::ModuleId modId = nodeItem->moduleId();
    const QString nodeTypeId = nodeItem->nodeTypeId();
    QPointer<GraphGraphicsView> self(this);
    QPointer<GraphEditorScene> scenePtr(m_graphScene);

    QMenu menu(this);
    menu.addAction(QStringLiteral("Toggle Breakpoint (F9)"), this, [self, nodeId]() {
        if (!self) {
            return;
        }
        emit self->toggleBreakpointRequested(nodeId);
    });

    if (modId.isValid()) {
        menu.addAction(QStringLiteral("Open Module Sub-Graph"), this, [self, modId]() {
            if (!self) {
                return;
            }
            emit self->openModuleRequested(modId);
        });
    }

    if (nodeTypeId != QLatin1String("Module:Input") &&
        nodeTypeId != QLatin1String("Module:Output")) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Delete Node"), this, [self, scenePtr, nodeId]() {
            if (!self || !scenePtr) {
                return;
            }
            if (auto* currentItem = scenePtr->findNodeItem(nodeId)) {
                currentItem->setSelected(true);
            }
            self->deleteSelection();
        });
    }
    menu.exec(globalPos);
}

void GraphGraphicsView::startWireDrag(GraphPortItem* startPort, const QPointF& scenePos) {
    cancelWireDrag();
    if (startPort == nullptr || m_graphScene == nullptr || startPort->scene() != m_graphScene) {
        return;
    }
    m_dragStartPort = startPort;
    m_dragStartPortId = startPort->portId();

    m_previewWire = new QGraphicsPathItem();
    m_previewWire->setZValue(5.0);
    QPen pen(portColorForType(startPort->dataType()), 2.2, Qt::DashLine);
    m_previewWire->setPen(pen);
    m_graphScene->addItem(m_previewWire);
    updateWireDrag(scenePos);
}

void GraphGraphicsView::updateWireDrag(const QPointF& scenePos) {
    GraphPortItem* startPort = (m_graphScene != nullptr && m_dragStartPortId.isValid())
        ? m_graphScene->findPortItem(m_dragStartPortId)
        : nullptr;
    if (startPort == nullptr || m_previewWire == nullptr || startPort->scene() != m_graphScene) {
        cancelWireDrag();
        return;
    }
    m_dragStartPort = startPort;
    const QPointF startPos = startPort->pinSceneCenter();
    if (startPort->direction() == core::PortDirection::Output) {
        m_previewWire->setPath(GraphEdgeItem::buildBezierPath(startPos, scenePos));
    } else {
        m_previewWire->setPath(GraphEdgeItem::buildBezierPath(scenePos, startPos));
    }
}

void GraphGraphicsView::finishWireDrag(const QPointF& scenePos) {
    const core::PortId startPortId = m_dragStartPortId;
    cancelWireDrag();

    if (!startPortId.isValid() || m_graphScene == nullptr || m_graphScene->graphModel() == nullptr) {
        return;
    }

    GraphPortItem* startPort = m_graphScene->findPortItem(startPortId);
    if (startPort == nullptr || startPort->scene() != m_graphScene) {
        return;
    }

    GraphPortItem* targetPort = nullptr;
    const QList<QGraphicsItem*> hitItems = m_graphScene->items(
        QRectF(scenePos.x() - 8.0, scenePos.y() - 8.0, 16.0, 16.0)
    );
    for (QGraphicsItem* hit : hitItems) {
        if (hit != nullptr && hit->type() == GraphPortItem::Type) {
            auto* candidate = static_cast<GraphPortItem*>(hit);
            if (candidate != startPort) {
                targetPort = candidate;
                break;
            }
        }
    }

    if (targetPort == nullptr) {
        return;
    }

    core::PortId outPortId = startPort->portId();
    core::PortId inPortId = targetPort->portId();
    if (startPort->direction() == core::PortDirection::Input &&
        targetPort->direction() == core::PortDirection::Output) {
        std::swap(outPortId, inPortId);
    }

    std::string reason;
    graph::Graph* graph = m_graphScene->graphModel();
    if (!graph->canConnect(outPortId, inPortId, &reason)) {
        core::Logger::instance().warn("Cannot connect ports: " + reason);
        return;
    }

    if (graph->addLink(outPortId, inPortId).isValid()) {
        m_graphScene->rebuildFromModel();
        emit graphModified();
    }
}

void GraphGraphicsView::cancelWireDrag() {
    if (m_previewWire != nullptr) {
        if (m_graphScene != nullptr && m_previewWire->scene() == m_graphScene) {
            m_graphScene->removeItem(m_previewWire);
        }
        delete m_previewWire;
        m_previewWire = nullptr;
    }
    m_dragStartPort = nullptr;
    m_dragStartPortId = {};
}

void GraphGraphicsView::showSearchableNodeMenu(const QPoint& globalPos, const QPointF& scenePos) {
    if (m_graphScene == nullptr || m_graphScene->graphModel() == nullptr) {
        return;
    }

    QMenu menu(this);
    auto* container = new QWidget(&menu);
    auto* layout = new QVBoxLayout(container);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    auto* searchEdit = new QLineEdit(container);
    searchEdit->setPlaceholderText(QStringLiteral("Search FlowGraph nodes..."));
    layout->addWidget(searchEdit);

    auto* listWidget = new QListWidget(container);
    listWidget->setMinimumSize(260, 230);
    layout->addWidget(listWidget);

    const auto descriptors = graph::NodeRegistry::instance().allDescriptors();
    QPointer<GraphGraphicsView> self(this);
    QPointer<GraphEditorScene> scenePtr(m_graphScene);
    QPointer<QListWidget> listPtr(listWidget);
    QPointer<QMenu> menuPtr(&menu);

    auto populateList = [listPtr, descriptors](const QString& filter) {
        if (!listPtr) {
            return;
        }
        listPtr->clear();
        for (const auto* desc : descriptors) {
            if (desc == nullptr || !desc->showInContextMenu) continue;
            const QString label = QStringLiteral("[%1] %2 (%3)")
                                      .arg(QString::fromStdString(desc->category),
                                           QString::fromStdString(desc->title),
                                           QString::fromStdString(desc->typeId));
            if (filter.isEmpty() || label.contains(filter, Qt::CaseInsensitive)) {
                auto* item = new QListWidgetItem(label, listPtr);
                item->setData(Qt::UserRole, QString::fromStdString(desc->typeId));
                item->setToolTip(QString::fromStdString(desc->description));
            }
        }
        if (listPtr->count() > 0) {
            listPtr->setCurrentRow(0);
        }
    };

    populateList(QString());
    connect(searchEdit, &QLineEdit::textChanged, &menu, [populateList](const QString& txt) {
        populateList(txt.trimmed());
    });

    auto spawnSelected = [self, scenePtr, listPtr, menuPtr, scenePos]() {
        if (!self || !scenePtr || scenePtr->graphModel() == nullptr || !listPtr) {
            return;
        }
        QListWidgetItem* current = listPtr->currentItem();
        if (current == nullptr) {
            return;
        }
        const std::string typeId = current->data(Qt::UserRole).toString().toStdString();
        const core::NodeId newId = graph::NodeRegistry::instance().createNodeInstance(
            *scenePtr->graphModel(),
            typeId,
            static_cast<float>(scenePos.x()),
            static_cast<float>(scenePos.y())
        );
        if (newId.isValid()) {
            scenePtr->rebuildFromModel();
            if (auto* item = scenePtr->findNodeItem(newId)) {
                item->setSelected(true);
            }
            emit self->graphModified();
        }
        if (menuPtr) {
            menuPtr->close();
        }
    };

    connect(listWidget, &QListWidget::itemClicked, &menu, [spawnSelected](QListWidgetItem*) {
        spawnSelected();
    });
    connect(searchEdit, &QLineEdit::returnPressed, &menu, [spawnSelected]() {
        spawnSelected();
    });

    auto* widgetAction = new QWidgetAction(&menu);
    widgetAction->setDefaultWidget(container);
    menu.addAction(widgetAction);

    searchEdit->setFocus();
    menu.exec(globalPos);
}

void GraphGraphicsView::editPortDefaultValue(GraphPortItem* portItem) {
    if (portItem == nullptr || m_graphScene == nullptr || m_graphScene->graphModel() == nullptr) {
        return;
    }

    const core::PortId portId = portItem->portId();
    graph::GraphPort* port = m_graphScene->graphModel()->findPort(portId);
    if (port == nullptr) {
        return;
    }

    QPointer<GraphGraphicsView> self(this);
    QPointer<GraphEditorScene> scenePtr(m_graphScene);
    bool ok = false;
    const QString current = QString::fromStdString(port->defaultValue.serializeToString());
    const QString input = QInputDialog::getText(
        this,
        QStringLiteral("Edit Port Value (%1)").arg(QString::fromStdString(core::toString(port->dataType))),
        QStringLiteral("%1:").arg(QString::fromStdString(port->name)),
        QLineEdit::Normal,
        current,
        &ok
    );

    if (!ok || !self || !scenePtr || scenePtr->graphModel() == nullptr) {
        return;
    }

    graph::GraphPort* livePort = scenePtr->graphModel()->findPort(portId);
    if (livePort == nullptr) {
        return;
    }
    livePort->defaultValue = graph::PortValue::deserializeFromString(livePort->dataType, input.toStdString());
    if (GraphPortItem* liveItem = scenePtr->findPortItem(portId)) {
        liveItem->setDefaultValueText(QString::fromStdString(livePort->defaultValue.serializeToString()));
    }
    emit self->graphModified();
}

void GraphGraphicsView::copySelectionToClipboard() {
    if (m_graphScene == nullptr || m_graphScene->graphModel() == nullptr) {
        return;
    }
    QClipboard* clipboard = QApplication::clipboard();
    if (clipboard == nullptr) {
        return;
    }

    const std::vector<core::NodeId> ids = selectedNodeIds();
    if (ids.empty()) {
        return;
    }

    const std::string xml = graph::GraphSerializer::serializeSelectionToXml(
        *m_graphScene->graphModel(),
        ids
    );
    clipboard->setText(QString::fromStdString(xml));
    core::Logger::instance().info(
        ("Copied " + std::to_string(ids.size()) + " FlowGraph node(s) to clipboard.")
    );
}

void GraphGraphicsView::pasteFromClipboard() {
    if (m_graphScene == nullptr || m_graphScene->graphModel() == nullptr) {
        return;
    }
    const QClipboard* clipboard = QApplication::clipboard();
    if (clipboard == nullptr) {
        return;
    }

    const QString text = clipboard->text();
    if (text.isEmpty()) {
        return;
    }

    const std::vector<core::NodeId> pasted = graph::GraphSerializer::pasteSelectionFromXml(
        text.toStdString(),
        *m_graphScene->graphModel(),
        28.0f,
        28.0f
    );
    if (pasted.empty()) {
        return;
    }

    m_graphScene->rebuildFromModel();
    m_graphScene->clearSelection();
    for (const core::NodeId id : pasted) {
        if (auto* item = m_graphScene->findNodeItem(id)) {
            item->setSelected(true);
        }
    }
    emit graphModified();
}

void GraphGraphicsView::deleteSelection() {
    if (m_graphScene == nullptr || m_graphScene->graphModel() == nullptr) {
        return;
    }

    graph::Graph* graph = m_graphScene->graphModel();
    std::vector<core::LinkId> linksToDelete;
    std::vector<core::NodeId> nodesToDelete;

    for (QGraphicsItem* item : m_graphScene->selectedItems()) {
        if (item == nullptr) continue;
        if (item->type() == GraphEdgeItem::Type) {
            linksToDelete.push_back(static_cast<GraphEdgeItem*>(item)->linkId());
        } else if (item->type() == GraphNodeItem::Type) {
            auto* nodeItem = static_cast<GraphNodeItem*>(item);
            if (nodeItem->nodeTypeId() != QLatin1String("Module:Input") &&
                nodeItem->nodeTypeId() != QLatin1String("Module:Output")) {
                nodesToDelete.push_back(nodeItem->nodeId());
            }
        }
    }

    if (linksToDelete.empty() && nodesToDelete.empty()) {
        return;
    }

    for (const core::LinkId linkId : linksToDelete) {
        graph->removeLink(linkId);
    }
    for (const core::NodeId nodeId : nodesToDelete) {
        graph->removeNode(nodeId);
    }

    m_graphScene->rebuildFromModel();
    emit graphModified();
}

// =============================================================================
// GraphEditorWidget
// =============================================================================
GraphEditorWidget::GraphEditorWidget(
    core::ISceneBridge* sceneBridge,
    QWidget* parent
)
    : QWidget(parent)
    , m_sceneBridge(sceneBridge)
    , m_activeGraph(&m_rootGraph)
    , m_evaluator(sceneBridge) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(4, 4, 4, 4);
    rootLayout->setSpacing(4);

    // Top Toolbar: Simulation, Debugger, Graph I/O, Breadcrumb
    auto* toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(2, 2, 2, 2);
    toolbar->setSpacing(4);

    m_runButton = new QPushButton(QStringLiteral("Run"), this);
    m_continueButton = new QPushButton(QStringLiteral("Continue (F5)"), this);
    m_stepButton = new QPushButton(QStringLiteral("Step (F10)"), this);
    m_stopButton = new QPushButton(QStringLiteral("Stop"), this);
    m_breakpointButton = new QPushButton(QStringLiteral("Breakpoint (F9)"), this);
    m_debugStatusLabel = new QLabel(QStringLiteral("Debugger: Idle"), this);
    m_debugStatusLabel->setObjectName(QStringLiteral("MutedHintLabel"));

    m_continueButton->setEnabled(false);
    m_stopButton->setEnabled(false);

    m_bindEntityButton = new QPushButton(QStringLiteral("Bind Entity"), this);
    auto* demoBtn = new QPushButton(QStringLiteral("Demo Graph"), this);
    auto* loadBtn = new QPushButton(QStringLiteral("Load XML..."), this);
    auto* saveBtn = new QPushButton(QStringLiteral("Save XML..."), this);
    auto* substBtn = new QPushButton(QStringLiteral("Substitutions..."), this);
    substBtn->setToolTip(QStringLiteral("Apply IrrCry entity ID substitutions from XML"));

    m_backRootButton = new QPushButton(QStringLiteral("Back to Root"), this);
    m_backRootButton->setVisible(false);

    const auto setButtonIcon = [](QPushButton* button, const QString& iconId) {
        if (button == nullptr) return;
        icons::applyButtonIcon(button, iconId, button->text(), 16);
    };
    setButtonIcon(m_runButton, QStringLiteral("play"));
    setButtonIcon(m_continueButton, QStringLiteral("refresh"));
    setButtonIcon(m_stepButton, QStringLiteral("keyframe"));
    setButtonIcon(m_stopButton, QStringLiteral("stop"));
    setButtonIcon(m_breakpointButton, QStringLiteral("condition_node"));
    setButtonIcon(m_bindEntityButton, QStringLiteral("object_reference"));
    setButtonIcon(demoBtn, QStringLiteral("flow_graph"));
    setButtonIcon(loadBtn, QStringLiteral("open_folder"));
    setButtonIcon(saveBtn, QStringLiteral("save"));
    setButtonIcon(substBtn, QStringLiteral("game_variable"));
    setButtonIcon(m_backRootButton, QStringLiteral("level_scene"));
    m_breadcrumbLabel = new QLabel(QStringLiteral("Graph: Root"), this);
    m_breadcrumbLabel->setObjectName(QStringLiteral("PanelTitleLabel"));

    connect(m_runButton, &QPushButton::clicked, this, &GraphEditorWidget::startSimulation);
    connect(m_continueButton, &QPushButton::clicked, this, &GraphEditorWidget::continueDebugger);
    connect(m_stepButton, &QPushButton::clicked, this, &GraphEditorWidget::stepDebugger);
    connect(m_stopButton, &QPushButton::clicked, this, &GraphEditorWidget::stopSimulation);
    connect(m_breakpointButton, &QPushButton::clicked, this, &GraphEditorWidget::toggleSelectedBreakpoints);
    connect(m_bindEntityButton, &QPushButton::clicked, this, &GraphEditorWidget::onAssignEntityClicked);
    connect(demoBtn, &QPushButton::clicked, this, &GraphEditorWidget::onDemoGraphClicked);
    connect(loadBtn, &QPushButton::clicked, this, &GraphEditorWidget::onLoadXmlClicked);
    connect(saveBtn, &QPushButton::clicked, this, &GraphEditorWidget::onSaveXmlClicked);
    connect(substBtn, &QPushButton::clicked, this, &GraphEditorWidget::onApplySubstitutionsClicked);
    connect(m_backRootButton, &QPushButton::clicked, this, &GraphEditorWidget::onBackToRootClicked);

    toolbar->addWidget(m_breadcrumbLabel);
    toolbar->addWidget(m_backRootButton);
    toolbar->addSpacing(8);
    toolbar->addWidget(m_runButton);
    toolbar->addWidget(m_continueButton);
    toolbar->addWidget(m_stepButton);
    toolbar->addWidget(m_stopButton);
    toolbar->addWidget(m_breakpointButton);
    toolbar->addSpacing(6);
    toolbar->addWidget(m_debugStatusLabel);
    toolbar->addStretch(1);
    toolbar->addWidget(m_bindEntityButton);
    toolbar->addWidget(demoBtn);
    toolbar->addWidget(loadBtn);
    toolbar->addWidget(saveBtn);
    toolbar->addWidget(substBtn);
    rootLayout->addLayout(toolbar);

    // Main Splitter: Left Explorer (Graph Tokens + Graph Modules) | Right Canvas
    auto* splitter = new QSplitter(Qt::Horizontal, this);

    auto* explorerPanel = new QWidget(splitter);
    auto* explorerLayout = new QVBoxLayout(explorerPanel);
    explorerLayout->setContentsMargins(2, 2, 2, 2);
    explorerLayout->setSpacing(6);

    // Graph Tokens Group
    auto* tokensGroup = new QGroupBox(QStringLiteral("Graph Tokens (Variables)"), explorerPanel);
    auto* tokensLayout = new QVBoxLayout(tokensGroup);
    tokensLayout->setContentsMargins(6, 6, 6, 6);
    tokensLayout->setSpacing(4);

    m_tokensList = new QListWidget(tokensGroup);
    tokensLayout->addWidget(m_tokensList, 1);

    auto* tokBtns = new QHBoxLayout();
    auto* addTokBtn = new QPushButton(QStringLiteral("+ Token"), tokensGroup);
    auto* getTokBtn = new QPushButton(QStringLiteral("Get"), tokensGroup);
    auto* setTokBtn = new QPushButton(QStringLiteral("Set"), tokensGroup);
    auto* delTokBtn = new QPushButton(QStringLiteral("Del"), tokensGroup);
    setButtonIcon(addTokBtn, QStringLiteral("add"));
    setButtonIcon(getTokBtn, QStringLiteral("game_variable"));
    setButtonIcon(setTokBtn, QStringLiteral("game_variable"));
    setButtonIcon(delTokBtn, QStringLiteral("delete"));
    connect(addTokBtn, &QPushButton::clicked, this, &GraphEditorWidget::onAddTokenClicked);
    connect(getTokBtn, &QPushButton::clicked, this, &GraphEditorWidget::onSpawnTokenGetClicked);
    connect(setTokBtn, &QPushButton::clicked, this, &GraphEditorWidget::onSpawnTokenSetClicked);
    connect(delTokBtn, &QPushButton::clicked, this, &GraphEditorWidget::onDeleteTokenClicked);
    tokBtns->addWidget(addTokBtn);
    tokBtns->addWidget(getTokBtn);
    tokBtns->addWidget(setTokBtn);
    tokBtns->addWidget(delTokBtn);
    tokensLayout->addLayout(tokBtns);
    explorerLayout->addWidget(tokensGroup, 1);

    // Graph Modules Group
    auto* modulesGroup = new QGroupBox(QStringLiteral("Graph Modules (Sub-Graphs)"), explorerPanel);
    auto* modulesLayout = new QVBoxLayout(modulesGroup);
    modulesLayout->setContentsMargins(6, 6, 6, 6);
    modulesLayout->setSpacing(4);

    m_modulesList = new QListWidget(modulesGroup);
    connect(m_modulesList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        onOpenSelectedModule();
    });
    modulesLayout->addWidget(m_modulesList, 1);

    auto* modBtns = new QHBoxLayout();
    auto* addModBtn = new QPushButton(QStringLiteral("+ Module"), modulesGroup);
    auto* collapseBtn = new QPushButton(QStringLiteral("Collapse"), modulesGroup);
    auto* callModBtn = new QPushButton(QStringLiteral("Call"), modulesGroup);
    auto* openModBtn = new QPushButton(QStringLiteral("Open"), modulesGroup);
    setButtonIcon(addModBtn, QStringLiteral("add"));
    setButtonIcon(collapseBtn, QStringLiteral("object_cluster"));
    setButtonIcon(callModBtn, QStringLiteral("flow_graph"));
    setButtonIcon(openModBtn, QStringLiteral("open_folder"));
    collapseBtn->setToolTip(QStringLiteral("Collapse selected nodes into a reusable Graph Module"));
    connect(addModBtn, &QPushButton::clicked, this, &GraphEditorWidget::onAddModuleClicked);
    connect(collapseBtn, &QPushButton::clicked, this, &GraphEditorWidget::onCollapseToModuleClicked);
    connect(callModBtn, &QPushButton::clicked, this, &GraphEditorWidget::onSpawnModuleCallClicked);
    connect(openModBtn, &QPushButton::clicked, this, &GraphEditorWidget::onOpenSelectedModule);
    modBtns->addWidget(addModBtn);
    modBtns->addWidget(collapseBtn);
    modBtns->addWidget(callModBtn);
    modBtns->addWidget(openModBtn);
    modulesLayout->addLayout(modBtns);
    explorerLayout->addWidget(modulesGroup, 1);

    m_scene = new GraphEditorScene(m_activeGraph, this);
    m_view = new GraphGraphicsView(m_scene, splitter);

    splitter->addWidget(explorerPanel);
    splitter->addWidget(m_view);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    rootLayout->addWidget(splitter, 1);

    connect(m_view, &GraphGraphicsView::toggleBreakpointRequested,
            this, &GraphEditorWidget::onToggleBreakpointForNode);
    connect(m_view, &GraphGraphicsView::openModuleRequested,
            this, &GraphEditorWidget::onOpenModuleById);
    connect(m_view, &GraphGraphicsView::stepRequested,
            this, &GraphEditorWidget::stepDebugger);
    connect(m_view, &GraphGraphicsView::continueRequested,
            this, &GraphEditorWidget::continueDebugger);
    connect(m_view, &GraphGraphicsView::graphModified, this, [this]() {
        refreshDebuggerUi();
    });

    QPointer<GraphEditorWidget> self(this);
    m_evaluator.setDebugCallback(
        [self](graph::DebugState state, const graph::Graph* pausedGraph, core::NodeId pausedNodeId) {
            if (!self) {
                return;
            }
            self->onDebugStateChanged(state, pausedGraph, pausedNodeId);
        }
    );

    m_simTimer.setInterval(16);
    connect(&m_simTimer, &QTimer::timeout, this, [self]() {
        if (!self) {
            return;
        }
        self->tickSimulation(0.016f);
    });
}

GraphEditorWidget::~GraphEditorWidget() {
    m_simTimer.stop();
    m_evaluator.setDebugCallback({});
}

void GraphEditorWidget::setSelectedSceneEntity(core::EntityId entityId) {
    m_selectedSceneEntity = entityId;
    if (m_bindEntityButton != nullptr) {
        m_bindEntityButton->setText(
            entityId.isValid()
                ? QStringLiteral("Bind Ent #%1").arg(entityId.value)
                : QStringLiteral("Bind Entity")
        );
    }
}

void GraphEditorWidget::populateDemoGraph(core::EntityId defaultEntityId) {
    stopSimulation();
    m_rootGraph.clear();
    m_evaluator.reset(&m_rootGraph);

    auto& reg = graph::NodeRegistry::instance();

    // Token: RotationSpeed = 45.0 deg/s
    const core::TokenId speedTokId = m_rootGraph.addToken(
        "RotationSpeed",
        core::PortDataType::Float,
        graph::PortValue::makeFloat(45.0f)
    );

    // Module: SpinEntity (Exec In, EntityId Entity, Float Speed, Float Dt -> Exec Out)
    graph::GraphModule spinMod;
    spinMod.name = "SpinEntity";
    spinMod.inputs = {
        {"In", core::PortDataType::Exec, {}},
        {"Entity", core::PortDataType::EntityReference, graph::PortValue::makeEntityId(defaultEntityId)},
        {"Speed", core::PortDataType::Float, graph::PortValue::makeFloat(45.0f)},
        {"Dt", core::PortDataType::Float, graph::PortValue::makeFloat(0.016f)}
    };
    spinMod.outputs = {
        {"Out", core::PortDataType::Exec, {}}
    };
    spinMod.subGraph = std::make_shared<graph::Graph>();
    const core::ModuleId modId = m_rootGraph.addModule(std::move(spinMod));
    if (auto* mod = m_rootGraph.findModule(modId)) {
        core::NodeId modInId, modOutId;
        for (const auto& sn : mod->subGraph->nodes()) {
            if (sn.typeId == "Module:Input") modInId = sn.id;
            if (sn.typeId == "Module:Output") modOutId = sn.id;
        }
        const core::NodeId mulId = reg.createNodeInstance(*mod->subGraph, "Math:Multiply", -20.0f, 110.0f);
        const core::NodeId rotId = reg.createNodeInstance(*mod->subGraph, "Scene:Rotate", 120.0f, -20.0f);
        if (auto* rotNode = mod->subGraph->findNode(rotId)) {
            if (auto* deltaPort = rotNode->findInputMutable("DeltaDeg")) {
                deltaPort->defaultValue = graph::PortValue::makeVec3({0.0f, 1.0f, 0.0f});
            }
        }
        if (auto* modOutNode = mod->subGraph->findNode(modOutId)) {
            modOutNode->posX = 400.0f;
            modOutNode->posY = -20.0f;
        }

        const auto* modIn = mod->subGraph->findNode(modInId);
        const auto* modOut = mod->subGraph->findNode(modOutId);
        const auto* mulNode = mod->subGraph->findNode(mulId);
        const auto* rotNode = mod->subGraph->findNode(rotId);
        if (modIn && modOut && mulNode && rotNode) {
            auto connectPorts = [&](const graph::GraphPort* outP, const graph::GraphPort* inP) {
                if (outP != nullptr && inP != nullptr) {
                    mod->subGraph->addLink(outP->id, inP->id);
                }
            };
            connectPorts(modIn->findOutput("In"), rotNode->findInput("In"));
            connectPorts(modIn->findOutput("Entity"), rotNode->findInput("Entity"));
            connectPorts(modIn->findOutput("Speed"), mulNode->findInput("A"));
            connectPorts(modIn->findOutput("Dt"), mulNode->findInput("B"));
            connectPorts(mulNode->findOutput("Result"), rotNode->findInput("Scale"));
            connectPorts(rotNode->findOutput("Out"), modOut->findInput("Out"));
        }
    }

    // Root Graph: OnStart -> Print, OnTick + Get RotationSpeed -> Module: SpinEntity
    const core::NodeId startId  = reg.createNodeInstance(m_rootGraph, "Time:OnStart", -280.0f, -150.0f);
    const core::NodeId printId  = reg.createNodeInstance(m_rootGraph, "Debug:Print", 0.0f, -150.0f);
    const core::NodeId tickId   = reg.createNodeInstance(m_rootGraph, "Time:OnTick", -280.0f, 10.0f);
    const core::NodeId getTokId = m_rootGraph.instantiateTokenNode(speedTokId, false, -280.0f, 155.0f);
    const core::NodeId callId   = m_rootGraph.instantiateModuleCall(modId, 20.0f, 10.0f);

    if (auto* printNode = m_rootGraph.findNode(printId)) {
        if (auto* msgPort = printNode->findInputMutable("Message")) {
            msgPort->defaultValue = graph::PortValue::makeString("FlowGraph M4 (Token + Module) Started!");
        }
    }
    if (auto* callNode = m_rootGraph.findNode(callId)) {
        callNode->targetEntityId = defaultEntityId;
        if (auto* entPort = callNode->findInputMutable("Entity")) {
            entPort->defaultValue = graph::PortValue::makeEntityId(defaultEntityId);
        }
    }

    const auto* startNode  = m_rootGraph.findNode(startId);
    const auto* printNode  = m_rootGraph.findNode(printId);
    const auto* tickNode   = m_rootGraph.findNode(tickId);
    const auto* getTokNode = m_rootGraph.findNode(getTokId);
    const auto* callNode   = m_rootGraph.findNode(callId);

    auto connectRoot = [&](const graph::GraphPort* outP, const graph::GraphPort* inP) {
        if (outP != nullptr && inP != nullptr) {
            m_rootGraph.addLink(outP->id, inP->id);
        }
    };
    if (startNode && printNode) {
        connectRoot(startNode->findOutput("Out"), printNode->findInput("In"));
    }
    if (tickNode && callNode && getTokNode) {
        connectRoot(tickNode->findOutput("Out"), callNode->findInput("In"));
        connectRoot(tickNode->findOutput("DeltaTime"), callNode->findInput("Dt"));
        connectRoot(getTokNode->findOutput("Value"), callNode->findInput("Speed"));
    }

    switchActiveGraph(&m_rootGraph, QStringLiteral("Graph: Root"));
    refreshTokensAndModulesLists();
    if (m_view != nullptr) {
        m_view->centerOn(-20.0, -20.0);
    }
}

void GraphEditorWidget::switchActiveGraph(graph::Graph* targetGraph, const QString& breadcrumb) {
    m_activeGraph = (targetGraph != nullptr) ? targetGraph : &m_rootGraph;
    if (m_activeGraph == &m_rootGraph) {
        m_activeModuleId = {};
        if (m_backRootButton != nullptr) m_backRootButton->setVisible(false);
    } else {
        if (m_backRootButton != nullptr) m_backRootButton->setVisible(true);
    }
    if (m_breadcrumbLabel != nullptr) m_breadcrumbLabel->setText(breadcrumb);
    if (m_scene != nullptr) m_scene->setGraphModel(m_activeGraph);
    refreshDebuggerUi();
}

void GraphEditorWidget::refreshTokensAndModulesLists() {
    if (m_tokensList != nullptr) {
        m_tokensList->clear();
        for (const auto& tok : m_rootGraph.tokens()) {
            const graph::PortValue liveVal = m_evaluator.runtimeTokenValue(m_rootGraph, tok.id);
            const QString text = QStringLiteral("%1 (%2 = %3)")
                                     .arg(QString::fromStdString(tok.name),
                                          QString::fromStdString(core::toString(tok.dataType)),
                                          QString::fromStdString(liveVal.serializeToString()));
            auto* item = new QListWidgetItem(text, m_tokensList);
            item->setData(Qt::UserRole, static_cast<qulonglong>(tok.id.value));
        }
    }

    if (m_modulesList != nullptr) {
        m_modulesList->clear();
        for (const auto& mod : m_rootGraph.modules()) {
            const QString text = QStringLiteral("%1 (%2 in / %3 out)")
                                     .arg(QString::fromStdString(mod.name))
                                     .arg(mod.inputs.size())
                                     .arg(mod.outputs.size());
            auto* item = new QListWidgetItem(text, m_modulesList);
            item->setData(Qt::UserRole, static_cast<qulonglong>(mod.id.value));
        }
    }
}

void GraphEditorWidget::refreshDebuggerUi() {
    if (m_scene == nullptr || m_activeGraph == nullptr) {
        return;
    }

    const core::NodeId pausedId =
        (m_evaluator.debugState() == graph::DebugState::Paused &&
         m_evaluator.pausedGraph() == m_activeGraph)
            ? m_evaluator.pausedNodeId()
            : core::NodeId{};

    m_scene->updateDebugVisuals(
        m_evaluator.recentActiveNodes(m_activeGraph),
        m_evaluator.recentActiveLinks(m_activeGraph),
        m_evaluator.breakpointsForGraph(m_activeGraph),
        pausedId
    );
}

void GraphEditorWidget::onDebugStateChanged(
    graph::DebugState state,
    const graph::Graph* pausedGraph,
    core::NodeId pausedNodeId
) {
    if (state == graph::DebugState::Paused) {
        m_simTimer.stop();
        if (m_continueButton != nullptr) m_continueButton->setEnabled(true);
        if (m_runButton != nullptr) m_runButton->setEnabled(false);
        if (m_stopButton != nullptr) m_stopButton->setEnabled(true);

        if (pausedGraph != nullptr && pausedGraph != m_activeGraph) {
            if (pausedGraph == &m_rootGraph) {
                switchActiveGraph(&m_rootGraph, QStringLiteral("Graph: Root"));
            } else {
                for (const auto& mod : m_rootGraph.modules()) {
                    if (mod.subGraph.get() == pausedGraph) {
                        m_activeModuleId = mod.id;
                        switchActiveGraph(
                            mod.subGraph.get(),
                            QStringLiteral("Graph: Root > Module: %1").arg(QString::fromStdString(mod.name))
                        );
                        break;
                    }
                }
            }
        }

        if (m_debugStatusLabel != nullptr) {
            m_debugStatusLabel->setText(
                QStringLiteral("Debugger: PAUSED @ Node #%1").arg(pausedNodeId.value)
            );
        }
    } else if (state == graph::DebugState::Running) {
        if (m_continueButton != nullptr) m_continueButton->setEnabled(false);
        if (m_simRunning && !m_simTimer.isActive()) {
            m_simTimer.start();
        }
        if (m_debugStatusLabel != nullptr) m_debugStatusLabel->setText(QStringLiteral("Debugger: Running"));
    } else {
        if (m_continueButton != nullptr) m_continueButton->setEnabled(false);
        if (m_debugStatusLabel != nullptr) m_debugStatusLabel->setText(QStringLiteral("Debugger: Idle"));
    }

    refreshDebuggerUi();
    refreshTokensAndModulesLists();
}

void GraphEditorWidget::startSimulation() {
    if (m_simRunning) {
        return;
    }
    m_simRunning = true;
    if (m_runButton != nullptr) m_runButton->setEnabled(false);
    if (m_stopButton != nullptr) m_stopButton->setEnabled(true);

    m_evaluator.reset(&m_rootGraph);
    m_evaluator.triggerStart(m_rootGraph);

    if (m_evaluator.debugState() != graph::DebugState::Paused) {
        m_simTimer.start();
    }

    emit simulationStateChanged(true);
    core::Logger::instance().info("FlowGraph simulation started.");
}

void GraphEditorWidget::stopSimulation() {
    if (!m_simRunning && m_evaluator.debugState() == graph::DebugState::Idle) {
        return;
    }
    m_simRunning = false;
    m_simTimer.stop();
    if (m_runButton != nullptr) m_runButton->setEnabled(true);
    if (m_continueButton != nullptr) m_continueButton->setEnabled(false);
    if (m_stopButton != nullptr) m_stopButton->setEnabled(false);

    m_evaluator.reset(&m_rootGraph);
    refreshDebuggerUi();
    refreshTokensAndModulesLists();
    emit simulationStateChanged(false);
    core::Logger::instance().info("FlowGraph simulation stopped.");
}

void GraphEditorWidget::continueDebugger() {
    if (m_evaluator.debugState() != graph::DebugState::Paused) {
        return;
    }
    m_evaluator.continueExecution();
    emit simulationMutatedScene();
    if (m_simRunning && m_evaluator.debugState() == graph::DebugState::Running && !m_simTimer.isActive()) {
        m_simTimer.start();
    }
}

void GraphEditorWidget::stepDebugger() {
    if (!m_simRunning) {
        m_simRunning = true;
        if (m_runButton != nullptr) m_runButton->setEnabled(false);
        if (m_stopButton != nullptr) m_stopButton->setEnabled(true);
        m_evaluator.reset(&m_rootGraph);
        m_evaluator.triggerStart(m_rootGraph);
        emit simulationStateChanged(true);
        if (m_evaluator.debugState() == graph::DebugState::Paused) {
            return;
        }
    }

    if (m_evaluator.debugState() != graph::DebugState::Paused) {
        m_simTimer.stop();
        m_evaluator.tick(m_rootGraph, 0.016f);
    } else {
        m_evaluator.stepNext();
    }
    emit simulationMutatedScene();
}

void GraphEditorWidget::toggleSelectedBreakpoints() {
    if (m_view == nullptr) {
        return;
    }
    for (const core::NodeId id : m_view->selectedNodeIds()) {
        onToggleBreakpointForNode(id);
    }
}

void GraphEditorWidget::onToggleBreakpointForNode(core::NodeId nodeId) {
    if (m_activeGraph == nullptr || !nodeId.isValid()) {
        return;
    }
    m_evaluator.toggleBreakpoint(m_activeGraph, nodeId);
    refreshDebuggerUi();
}

void GraphEditorWidget::tickSimulation(float deltaSec) {
    if (m_evaluator.debugState() == graph::DebugState::Paused) {
        return;
    }
    emit simulationTicked(deltaSec);
    m_evaluator.tick(m_rootGraph, deltaSec);
    refreshDebuggerUi();
    refreshTokensAndModulesLists();
    emit simulationMutatedScene();
}

void GraphEditorWidget::triggerNamedEvent(
    const std::string& eventName,
    core::EntityId sourceEntity,
    const std::string& payload
) {
    if (!m_simRunning) return;
    m_evaluator.triggerNamedEvent(m_rootGraph, eventName, sourceEntity, payload);
    refreshDebuggerUi();
    emit simulationMutatedScene();
}

void GraphEditorWidget::triggerPhysicsEvent(
    graph::GraphEvaluator::PhysicsGraphEventKind kind,
    core::EntityId entityA,
    core::EntityId entityB,
    const core::Vec3& hitPoint,
    const core::Vec3& normal
) {
    if (!m_simRunning) return;
    m_evaluator.triggerPhysicsEvent(m_rootGraph, kind, entityA, entityB, hitPoint, normal);
    refreshDebuggerUi();
    emit simulationMutatedScene();
}

void GraphEditorWidget::onAssignEntityClicked() {
    if (!m_selectedSceneEntity.isValid() || m_view == nullptr || m_activeGraph == nullptr) {
        if (!m_selectedSceneEntity.isValid()) {
            core::Logger::instance().warn("No scene entity selected to bind.");
        }
        return;
    }

    int boundCount = 0;
    for (const core::NodeId id : m_view->selectedNodeIds()) {
        if (auto* node = m_activeGraph->findNode(id)) {
            node->targetEntityId = m_selectedSceneEntity;
            if (auto* entPort = node->findInputMutable("Entity")) {
                entPort->defaultValue = graph::PortValue::makeEntityId(m_selectedSceneEntity);
            }
            if (m_scene != nullptr) {
                if (auto* item = m_scene->findNodeItem(id)) {
                    item->setTargetEntityId(m_selectedSceneEntity);
                    item->refreshPortValues(*node);
                }
            }
            ++boundCount;
        }
    }

    if (boundCount > 0) {
        core::Logger::instance().info(
            ("Bound Entity #" + std::to_string(m_selectedSceneEntity.value) +
             " to " + std::to_string(boundCount) + " node(s).")
        );
    }
}

void GraphEditorWidget::onDemoGraphClicked() {
    const core::EntityId target = m_selectedSceneEntity.isValid()
        ? m_selectedSceneEntity
        : core::EntityId{1};
    populateDemoGraph(target);
}

void GraphEditorWidget::onAddTokenClicked() {
    QPointer<GraphEditorWidget> self(this);
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("New Graph Token"));
    auto* form = new QFormLayout(&dlg);

    auto* nameEdit = new QLineEdit(QStringLiteral("MyToken"), &dlg);
    auto* typeCombo = new QComboBox(&dlg);
    typeCombo->addItem(QStringLiteral("Bool"), static_cast<int>(core::PortDataType::Bool));
    typeCombo->addItem(QStringLiteral("Int"), static_cast<int>(core::PortDataType::Int));
    typeCombo->addItem(QStringLiteral("Float"), static_cast<int>(core::PortDataType::Float));
    typeCombo->addItem(QStringLiteral("Vec3"), static_cast<int>(core::PortDataType::Vec3));
    typeCombo->addItem(QStringLiteral("String"), static_cast<int>(core::PortDataType::String));
    typeCombo->addItem(QStringLiteral("EntityId"), static_cast<int>(core::PortDataType::EntityReference));
    typeCombo->setCurrentIndex(2); // Float

    auto* valueEdit = new QLineEdit(QStringLiteral("1.0"), &dlg);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    form->addRow(QStringLiteral("Name:"), nameEdit);
    form->addRow(QStringLiteral("Type:"), typeCombo);
    form->addRow(QStringLiteral("Initial Value:"), valueEdit);
    form->addRow(buttons);

    if (dlg.exec() != QDialog::Accepted || !self) {
        return;
    }

    const std::string name = nameEdit->text().trimmed().toStdString();
    if (name.empty()) {
        return;
    }
    const QVariant typeData = typeCombo->currentData();
    const auto type = typeData.isValid()
        ? static_cast<core::PortDataType>(typeData.toInt())
        : core::PortDataType::Float;
    const graph::PortValue initVal = graph::PortValue::deserializeFromString(type, valueEdit->text().toStdString());

    if (m_rootGraph.addToken(name, type, initVal).isValid()) {
        refreshTokensAndModulesLists();
    }
}

void GraphEditorWidget::onSpawnTokenGetClicked() {
    if (m_tokensList == nullptr || m_activeGraph == nullptr) return;
    auto* item = m_tokensList->currentItem();
    if (item == nullptr) return;
    const core::TokenId tokId{item->data(Qt::UserRole).toULongLong()};
    const auto* tok = m_rootGraph.findToken(tokId);
    if (tok == nullptr) return;

    // Build node directly on active graph using token metadata from rootGraph
    graph::GraphNode node;
    node.typeId = "Token:Get";
    node.title = "Get " + tok->name;
    node.category = "Token";
    node.tokenId = tok->id;
    node.posX = 0.0f;
    node.posY = 0.0f;
    graph::GraphPort out;
    out.name = "Value";
    out.dataType = tok->dataType;
    out.direction = core::PortDirection::Output;
    out.defaultValue = tok->initialValue;
    node.outputs.push_back(std::move(out));

    m_activeGraph->addNode(std::move(node));
    if (m_scene != nullptr) m_scene->rebuildFromModel();
    refreshDebuggerUi();
}

void GraphEditorWidget::onSpawnTokenSetClicked() {
    if (m_tokensList == nullptr || m_activeGraph == nullptr) return;
    auto* item = m_tokensList->currentItem();
    if (item == nullptr) return;
    const core::TokenId tokId{item->data(Qt::UserRole).toULongLong()};
    const auto* tok = m_rootGraph.findToken(tokId);
    if (tok == nullptr) return;

    graph::GraphNode node;
    node.typeId = "Token:Set";
    node.title = "Set " + tok->name;
    node.category = "Token";
    node.tokenId = tok->id;
    node.posX = 40.0f;
    node.posY = 40.0f;

    graph::GraphPort execIn{{}, {}, "In", core::PortDataType::Exec, core::PortDirection::Input, {}};
    graph::GraphPort valIn{{}, {}, "Value", tok->dataType, core::PortDirection::Input, tok->initialValue};
    graph::GraphPort execOut{{}, {}, "Out", core::PortDataType::Exec, core::PortDirection::Output, {}};
    graph::GraphPort valOut{{}, {}, "Value", tok->dataType, core::PortDirection::Output, tok->initialValue};
    node.inputs = {std::move(execIn), std::move(valIn)};
    node.outputs = {std::move(execOut), std::move(valOut)};

    m_activeGraph->addNode(std::move(node));
    if (m_scene != nullptr) m_scene->rebuildFromModel();
    refreshDebuggerUi();
}

void GraphEditorWidget::onDeleteTokenClicked() {
    if (m_tokensList == nullptr) return;
    auto* item = m_tokensList->currentItem();
    if (item == nullptr) return;
    const core::TokenId tokId{item->data(Qt::UserRole).toULongLong()};
    if (m_rootGraph.removeToken(tokId)) {
        refreshTokensAndModulesLists();
    }
}

void GraphEditorWidget::onAddModuleClicked() {
    QPointer<GraphEditorWidget> self(this);
    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        QStringLiteral("New Graph Module"),
        QStringLiteral("Module name:"),
        QLineEdit::Normal,
        QStringLiteral("CustomModule"),
        &ok
    ).trimmed();
    if (!self || !ok || name.isEmpty()) {
        return;
    }

    graph::GraphModule mod;
    mod.name = name.toStdString();
    mod.inputs = {
        {"In", core::PortDataType::Exec, {}},
        {"Value", core::PortDataType::Float, graph::PortValue::makeFloat(1.0f)}
    };
    mod.outputs = {
        {"Out", core::PortDataType::Exec, {}},
        {"Result", core::PortDataType::Float, graph::PortValue::makeFloat(0.0f)}
    };
    mod.subGraph = std::make_shared<graph::Graph>();
    const core::ModuleId modId = m_rootGraph.addModule(std::move(mod));
    refreshTokensAndModulesLists();
    onOpenModuleById(modId);
}

void GraphEditorWidget::onCollapseToModuleClicked() {
    if (m_view == nullptr) return;
    const std::vector<core::NodeId> selectedIds = m_view->selectedNodeIds();
    if (selectedIds.empty() || m_activeGraph != &m_rootGraph) {
        core::Logger::instance().warn("Select one or more nodes in the Root graph to collapse into a Module.");
        return;
    }

    QPointer<GraphEditorWidget> self(this);
    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        QStringLiteral("Collapse Selection to Module"),
        QStringLiteral("Module name:"),
        QLineEdit::Normal,
        QStringLiteral("SubRoutine"),
        &ok
    ).trimmed();
    if (!self || !ok || name.isEmpty()) {
        return;
    }

    const std::string fragXml = graph::GraphSerializer::serializeSelectionToXml(m_rootGraph, selectedIds);

    graph::GraphModule mod;
    mod.name = name.toStdString();
    mod.inputs = {{"In", core::PortDataType::Exec, {}}};
    mod.outputs = {{"Out", core::PortDataType::Exec, {}}};
    mod.subGraph = std::make_shared<graph::Graph>();

    const core::ModuleId modId = m_rootGraph.addModule(std::move(mod));
    auto* createdMod = m_rootGraph.findModule(modId);
    if (createdMod == nullptr || !createdMod->subGraph) {
        return;
    }

    (void)graph::GraphSerializer::pasteSelectionFromXml(fragXml, *createdMod->subGraph, 0.0f, 0.0f); /* created ids are queried via the model afterwards */

    float avgX = 0.0f;
    float avgY = 0.0f;
    for (const core::NodeId id : selectedIds) {
        if (const auto* n = m_rootGraph.findNode(id)) {
            avgX += n->posX;
            avgY += n->posY;
        }
        m_rootGraph.removeNode(id);
    }
    avgX /= static_cast<float>(selectedIds.size());
    avgY /= static_cast<float>(selectedIds.size());

    m_rootGraph.instantiateModuleCall(modId, avgX, avgY);
    if (m_scene != nullptr) m_scene->rebuildFromModel();
    refreshTokensAndModulesLists();
    refreshDebuggerUi();
}

void GraphEditorWidget::onSpawnModuleCallClicked() {
    if (m_modulesList == nullptr || m_activeGraph == nullptr) return;
    auto* item = m_modulesList->currentItem();
    if (item == nullptr) return;
    const core::ModuleId modId{item->data(Qt::UserRole).toULongLong()};
    if (m_activeGraph == &m_rootGraph) {
        m_rootGraph.instantiateModuleCall(modId, 0.0f, 0.0f);
    } else if (const auto* mod = m_rootGraph.findModule(modId)) {
        if (modId == m_activeModuleId) {
            core::Logger::instance().warn("Cannot instantiate a GraphModule recursively inside itself.");
            return;
        }
        graph::GraphNode callNode;
        callNode.typeId = "Module:Call";
        callNode.title = "Module: " + mod->name;
        callNode.category = "Module";
        callNode.moduleId = modId;
        for (const auto& mp : mod->inputs) {
            callNode.inputs.push_back({{}, {}, mp.name, mp.dataType, core::PortDirection::Input, mp.defaultValue});
        }
        for (const auto& mp : mod->outputs) {
            callNode.outputs.push_back({{}, {}, mp.name, mp.dataType, core::PortDirection::Output, mp.defaultValue});
        }
        m_activeGraph->addNode(std::move(callNode));
    }
    if (m_scene != nullptr) m_scene->rebuildFromModel();
    refreshDebuggerUi();
}

void GraphEditorWidget::onOpenSelectedModule() {
    if (m_modulesList == nullptr) return;
    auto* item = m_modulesList->currentItem();
    if (item == nullptr) return;
    const core::ModuleId modId{item->data(Qt::UserRole).toULongLong()};
    onOpenModuleById(modId);
}

void GraphEditorWidget::onOpenModuleById(core::ModuleId moduleId) {
    auto* mod = m_rootGraph.findModule(moduleId);
    if (mod == nullptr || !mod->subGraph) {
        return;
    }
    m_activeModuleId = moduleId;
    switchActiveGraph(
        mod->subGraph.get(),
        QStringLiteral("Graph: Root > Module: %1").arg(QString::fromStdString(mod->name))
    );
    if (m_view != nullptr) m_view->centerOn(100.0, 40.0);
}

void GraphEditorWidget::onBackToRootClicked() {
    switchActiveGraph(&m_rootGraph, QStringLiteral("Graph: Root"));
}

void GraphEditorWidget::onSaveXmlClicked() {
    QPointer<GraphEditorWidget> self(this);
    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Save FlowGraph XML"),
        QStringLiteral("flowgraph.xml"),
        QStringLiteral("FlowGraph XML (*.xml)")
    );
    if (!self || path.isEmpty()) {
        return;
    }

    std::string err;
    if (graph::GraphSerializer::saveToFile(m_rootGraph, path.toUtf8().toStdString(), &err)) {
        core::Logger::instance().info("Saved FlowGraph XML: " + path.toUtf8().toStdString());
    } else {
        core::Logger::instance().error(err);
    }
}

void GraphEditorWidget::onLoadXmlClicked() {
    QPointer<GraphEditorWidget> self(this);
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Load FlowGraph XML"),
        QString(),
        QStringLiteral("FlowGraph XML (*.xml)")
    );
    if (self && !path.isEmpty()) {
        loadXmlFile(path);
    }
}

core::NodeId GraphEditorWidget::addScriptClassNode(
    const std::string& classGuid,
    const std::string& className,
    const std::vector<std::pair<std::string, core::PortDataType>>& fields) {
    if (m_activeGraph == nullptr || classGuid.empty() || className.empty()) return {};
    const std::string classTypeId = "ScriptClass." + classGuid;
    for (const auto& existing : m_activeGraph->nodes()) {
        if (existing.typeId == classTypeId) {
            if (m_scene != nullptr) m_scene->rebuildFromModel();
            if (m_view != nullptr && m_scene != nullptr) {
                if (auto* item = m_scene->findNodeItem(existing.id)) m_view->centerOn(item);
            }
            return existing.id;
        }
    }
    stopSimulation();
    graph::GraphNode node;
    node.typeId = classTypeId;
    node.title = className;
    node.category = "Script Classes";
    const std::size_t nodeIndex = m_activeGraph->nodes().size();
    node.posX = 180.0f + static_cast<float>(nodeIndex % 4u) * 280.0f;
    node.posY = 120.0f + static_cast<float>(nodeIndex / 4u) * 190.0f;

    graph::GraphPort execIn;
    execIn.name = "In";
    execIn.dataType = core::PortDataType::Exec;
    execIn.direction = core::PortDirection::Input;
    execIn.defaultValue = graph::PortValue::makeDefault(execIn.dataType);
    node.inputs.push_back(std::move(execIn));

    graph::GraphPort execOut;
    execOut.name = "Out";
    execOut.dataType = core::PortDataType::Exec;
    execOut.direction = core::PortDirection::Output;
    execOut.defaultValue = graph::PortValue::makeDefault(execOut.dataType);
    node.outputs.push_back(std::move(execOut));

    for (const auto& [fieldName, fieldType] : fields) {
        graph::GraphPort input;
        input.name = fieldName;
        input.dataType = fieldType;
        input.direction = core::PortDirection::Input;
        input.defaultValue = graph::PortValue::makeDefault(fieldType);
        node.inputs.push_back(std::move(input));
    }
    const core::NodeId created = m_activeGraph->addNode(std::move(node));
    if (!created.isValid()) return {};
    if (m_scene != nullptr) m_scene->rebuildFromModel();
    refreshTokensAndModulesLists();
    refreshDebuggerUi();
    if (m_view != nullptr && m_scene != nullptr) {
        if (auto* item = m_scene->findNodeItem(created)) m_view->centerOn(item);
    }
    core::Logger::instance().info("Added .eclass FlowGraph node: " + className + " [" + classGuid + "]");
    return created;
}

void GraphEditorWidget::loadXmlFile(const QString& filePath) {
    stopSimulation();
    std::string err;
    if (graph::GraphSerializer::loadFromFile(filePath.toUtf8().toStdString(), m_rootGraph, &err)) {
        switchActiveGraph(&m_rootGraph, QStringLiteral("Graph: Root"));
        refreshTokensAndModulesLists();
        core::Logger::instance().info("Loaded FlowGraph XML: " + filePath.toUtf8().toStdString());
    } else {
        core::Logger::instance().error(err);
    }
}

void GraphEditorWidget::onApplySubstitutionsClicked() {
    QPointer<GraphEditorWidget> self(this);
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Load Substitutions.xml"),
        QString(),
        QStringLiteral("Substitutions XML (*.xml)")
    );
    if (!self || path.isEmpty()) return;

    std::unordered_map<core::EntityId, core::EntityId> remap;
    std::string err;
    if (!graph::GraphSerializer::loadSubstitutionsFile(path.toUtf8().toStdString(), remap, &err)) {
        core::Logger::instance().error(err);
        return;
    }

    const std::size_t count = graph::GraphSerializer::applyEntitySubstitutions(m_rootGraph, remap);
    if (m_scene != nullptr) m_scene->rebuildFromModel();
    refreshTokensAndModulesLists();
    refreshDebuggerUi();
    core::Logger::instance().info(
        "Applied Substitutions.xml (" + std::to_string(count) + " EntityId reference(s) updated)."
    );
}

} // namespace irrcry::editor
