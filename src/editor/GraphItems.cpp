#include "editor/GraphItems.h"
#include "editor/GraphEditorWidget.h"

#include <QFont>
#include <QGraphicsSceneHoverEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPen>
#include <QPolygonF>
#include <QStyleOptionGraphicsItem>

#include <algorithm>
#include <cmath>

namespace irrcry::editor {

namespace {
constexpr qreal kHeaderHeight = 26.0;
constexpr qreal kNodePaddingY = 8.0;
constexpr qreal kNodeMinWidth = 228.0;
} // namespace

QColor portColorForType(core::PortDataType type) {
    switch (type) {
        case core::PortDataType::Exec:     return QColor(240, 242, 246);
        case core::PortDataType::Bool:     return QColor(223, 75, 75);
        case core::PortDataType::Int:      return QColor(44, 184, 168);
        case core::PortDataType::Float:    return QColor(98, 201, 94);
        case core::PortDataType::Vec3:     return QColor(229, 170, 56);
        case core::PortDataType::String:   return QColor(190, 110, 230);
        case core::PortDataType::EntityReference: return QColor(77, 160, 238);
        case core::PortDataType::Geometry: return QColor(94, 194, 164);
        case core::PortDataType::Vec2: return QColor(224, 142, 82);
        case core::PortDataType::Vec4: return QColor(213, 122, 184);
        case core::PortDataType::Quaternion: return QColor(155, 132, 230);
    }
    return QColor(180, 180, 180);
}

QColor categoryHeaderColor(const QString& category) {
    if (category == QLatin1String("Time"))    return QColor(45, 95, 125);
    if (category == QLatin1String("Scene"))   return QColor(140, 82, 34);
    if (category == QLatin1String("Math"))    return QColor(46, 110, 72);
    if (category == QLatin1String("Logic"))   return QColor(115, 56, 66);
    if (category == QLatin1String("Compare")) return QColor(91, 76, 122);
    if (category == QLatin1String("Debug"))   return QColor(76, 85, 96);
    if (category == QLatin1String("Token"))   return QColor(42, 112, 122);
    if (category == QLatin1String("Module"))  return QColor(109, 67, 138);
    return QColor(62, 68, 78);
}

// =============================================================================
// GraphPortItem
// =============================================================================
GraphPortItem::GraphPortItem(const graph::GraphPort& port, GraphNodeItem* parentNode)
    : QGraphicsItem(parentNode)
    , m_parentNode(parentNode)
    , m_portId(port.id)
    , m_nodeId(port.nodeId)
    , m_dataType(port.dataType)
    , m_direction(port.direction)
    , m_name(QString::fromStdString(port.name))
    , m_defaultValueText(QString::fromStdString(port.defaultValue.serializeToString())) {
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setToolTip(QStringLiteral("%1 (%2)").arg(m_name, QString::fromStdString(core::toString(m_dataType))));
}

QRectF GraphPortItem::boundingRect() const {
    if (m_direction == core::PortDirection::Input) {
        return QRectF(-10.0, -kRowHeight * 0.5, 130.0, kRowHeight);
    }
    return QRectF(-120.0, -kRowHeight * 0.5, 130.0, kRowHeight);
}

void GraphPortItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) {
    if (painter == nullptr) {
        return;
    }
    const QColor col = portColorForType(m_dataType);
    const qreal radius = m_hovered ? (kPinRadius + 1.5) : kPinRadius;

    QPen pinPen(col.lighter(125), 1.4);
    QBrush pinBrush = (m_connected || m_hovered) ? QBrush(col) : QBrush(QColor(24, 27, 31));

    painter->setPen(pinPen);
    painter->setBrush(pinBrush);

    if (m_dataType == core::PortDataType::Exec) {
        QPolygonF arrow;
        arrow << QPointF(-radius, -radius)
              << QPointF(radius * 0.2, -radius)
              << QPointF(radius + 1.5, 0.0)
              << QPointF(radius * 0.2, radius)
              << QPointF(-radius, radius);
        painter->drawPolygon(arrow);
    } else {
        painter->drawEllipse(QPointF(0.0, 0.0), radius, radius);
    }

    QFont font(QStringLiteral("Segoe UI"), 8);
    painter->setFont(font);
    painter->setPen(QColor(220, 224, 230));

    if (m_direction == core::PortDirection::Input) {
        QString label = m_name;
        if (!m_connected && m_dataType != core::PortDataType::Exec && !m_defaultValueText.isEmpty()) {
            label += QStringLiteral(" [%1]").arg(m_defaultValueText);
        }
        painter->drawText(QRectF(10.0, -kRowHeight * 0.5, 118.0, kRowHeight),
                          Qt::AlignVCenter | Qt::AlignLeft, label);
    } else {
        painter->drawText(QRectF(-118.0, -kRowHeight * 0.5, 108.0, kRowHeight),
                          Qt::AlignVCenter | Qt::AlignRight, m_name);
    }
}

void GraphPortItem::setDefaultValueText(const QString& text) {
    m_defaultValueText = text;
    update();
}

void GraphPortItem::setConnected(bool connected) {
    m_connected = connected;
    update();
}

QPointF GraphPortItem::pinSceneCenter() const {
    return mapToScene(QPointF(0.0, 0.0));
}

void GraphPortItem::hoverEnterEvent(QGraphicsSceneHoverEvent* event) {
    m_hovered = true;
    update();
    QGraphicsItem::hoverEnterEvent(event);
}

void GraphPortItem::hoverLeaveEvent(QGraphicsSceneHoverEvent* event) {
    m_hovered = false;
    update();
    QGraphicsItem::hoverLeaveEvent(event);
}

// =============================================================================
// GraphNodeItem
// =============================================================================
GraphNodeItem::GraphNodeItem(const graph::GraphNode& node, GraphEditorScene* graphScene)
    : m_graphScene(graphScene)
    , m_nodeId(node.id)
    , m_typeId(QString::fromStdString(node.typeId))
    , m_title(QString::fromStdString(node.title))
    , m_category(QString::fromStdString(node.category))
    , m_targetEntityId(node.targetEntityId)
    , m_moduleId(node.moduleId) {
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setPos(node.posX, node.posY);
    setZValue(1.0);
    buildPorts(node);
}

void GraphNodeItem::buildPorts(const graph::GraphNode& node) {
    const std::size_t rows = std::max<std::size_t>(1, std::max(node.inputs.size(), node.outputs.size()));
    m_width = kNodeMinWidth;
    m_height = kHeaderHeight + kNodePaddingY * 2.0 + static_cast<qreal>(rows) * GraphPortItem::kRowHeight;

    for (std::size_t i = 0; i < node.inputs.size(); ++i) {
        auto* portItem = new GraphPortItem(node.inputs[i], this);
        const qreal y = kHeaderHeight + kNodePaddingY + (static_cast<qreal>(i) + 0.5) * GraphPortItem::kRowHeight;
        portItem->setPos(0.0, y);
        m_inputPorts.push_back(portItem);
    }

    for (std::size_t i = 0; i < node.outputs.size(); ++i) {
        auto* portItem = new GraphPortItem(node.outputs[i], this);
        const qreal y = kHeaderHeight + kNodePaddingY + (static_cast<qreal>(i) + 0.5) * GraphPortItem::kRowHeight;
        portItem->setPos(m_width, y);
        m_outputPorts.push_back(portItem);
    }
}

QRectF GraphNodeItem::boundingRect() const {
    return QRectF(-10.0, -8.0, m_width + 20.0, m_height + 16.0);
}

void GraphNodeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) {
    if (painter == nullptr) {
        return;
    }
    const QRectF cardRect(0.0, 0.0, m_width, m_height);

    // Drop shadow
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(10, 12, 14, 130));
    painter->drawRoundedRect(cardRect.translated(3.0, 4.0), 6.0, 6.0);

    // Body + border state priority: Paused Debugger > Active Trace > Selected > Default
    QColor borderColor(62, 68, 78);
    qreal borderWidth = 1.1;
    if (m_pausedHere) {
        borderColor = QColor(251, 191, 36);
        borderWidth = 3.0;
    } else if (m_activeHighlight) {
        borderColor = QColor(86, 224, 118);
        borderWidth = 2.2;
    } else if (isSelected()) {
        borderColor = QColor(217, 119, 36);
        borderWidth = 2.0;
    }

    painter->setBrush(QColor(38, 42, 48, 242));
    painter->setPen(QPen(borderColor, borderWidth));
    painter->drawRoundedRect(cardRect, 5.0, 5.0);

    // Header band
    QPainterPath headerPath;
    headerPath.addRoundedRect(QRectF(0.0, 0.0, m_width, kHeaderHeight), 5.0, 5.0);
    QPainterPath squareBottom;
    squareBottom.addRect(QRectF(0.0, kHeaderHeight - 5.0, m_width, 5.0));
    headerPath = headerPath.united(squareBottom);

    painter->setPen(Qt::NoPen);
    painter->setBrush(categoryHeaderColor(m_category));
    painter->drawPath(headerPath);

    // Breakpoint indicator dot on top-left corner
    const qreal titleLeft = m_hasBreakpoint ? 20.0 : 8.0;
    if (m_hasBreakpoint) {
        painter->setBrush(m_pausedHere ? QColor(251, 191, 36) : QColor(224, 62, 62));
        painter->setPen(QPen(QColor(245, 245, 245), 1.2));
        painter->drawEllipse(QPointF(10.0, kHeaderHeight * 0.5), 5.5, 5.5);
    }

    // Title text
    QFont titleFont(QStringLiteral("Segoe UI"), 9, QFont::DemiBold);
    painter->setFont(titleFont);
    painter->setPen(QColor(244, 246, 248));
    painter->drawText(QRectF(titleLeft, 0.0, m_width - titleLeft - 68.0, kHeaderHeight),
                      Qt::AlignVCenter | Qt::AlignLeft, m_title);

    // Right badge: Paused > Target Entity > Sub-Graph hint
    if (m_pausedHere) {
        QFont badgeFont(QStringLiteral("Segoe UI"), 7, QFont::Bold);
        painter->setFont(badgeFont);
        const QRectF badgeRect(m_width - 62.0, 4.0, 54.0, kHeaderHeight - 8.0);
        painter->setBrush(QColor(251, 191, 36));
        painter->setPen(Qt::NoPen);
        painter->drawRoundedRect(badgeRect, 3.0, 3.0);
        painter->setPen(QColor(20, 20, 20));
        painter->drawText(badgeRect, Qt::AlignCenter, QStringLiteral("PAUSED"));
    } else if (m_targetEntityId.isValid()) {
        QFont badgeFont(QStringLiteral("Segoe UI"), 7, QFont::Bold);
        painter->setFont(badgeFont);
        const QRectF badgeRect(m_width - 62.0, 4.0, 54.0, kHeaderHeight - 8.0);
        painter->setBrush(QColor(22, 25, 30, 190));
        painter->setPen(QColor(77, 160, 238));
        painter->drawRoundedRect(badgeRect, 3.0, 3.0);
        painter->setPen(QColor(168, 212, 252));
        painter->drawText(badgeRect, Qt::AlignCenter, QStringLiteral("Ent #%1").arg(m_targetEntityId.value));
    } else if (m_typeId == QLatin1String("Module:Call")) {
        QFont badgeFont(QStringLiteral("Segoe UI"), 7, QFont::Bold);
        painter->setFont(badgeFont);
        const QRectF badgeRect(m_width - 62.0, 4.0, 54.0, kHeaderHeight - 8.0);
        painter->setBrush(QColor(22, 25, 30, 190));
        painter->setPen(QColor(175, 130, 220));
        painter->drawRoundedRect(badgeRect, 3.0, 3.0);
        painter->setPen(QColor(218, 190, 248));
        painter->drawText(badgeRect, Qt::AlignCenter, QStringLiteral("SUBGRAPH"));
    }
}

GraphPortItem* GraphNodeItem::findPortItem(core::PortId portId) const {
    for (auto* p : m_inputPorts) {
        if (p != nullptr && p->portId() == portId) return p;
    }
    for (auto* p : m_outputPorts) {
        if (p != nullptr && p->portId() == portId) return p;
    }
    return nullptr;
}

void GraphNodeItem::setTargetEntityId(core::EntityId entityId) {
    m_targetEntityId = entityId;
    update();
}

void GraphNodeItem::setActiveHighlight(bool active) {
    if (m_activeHighlight != active) {
        m_activeHighlight = active;
        update();
    }
}

void GraphNodeItem::setHasBreakpoint(bool enabled) {
    if (m_hasBreakpoint != enabled) {
        m_hasBreakpoint = enabled;
        update();
    }
}

void GraphNodeItem::setPausedHere(bool paused) {
    if (m_pausedHere != paused) {
        m_pausedHere = paused;
        update();
    }
}

void GraphNodeItem::refreshPortValues(const graph::GraphNode& node) {
    for (std::size_t i = 0; i < node.inputs.size() && i < m_inputPorts.size(); ++i) {
        if (m_inputPorts[i] == nullptr) {
            continue;
        }
        m_inputPorts[i]->setDefaultValueText(
            QString::fromStdString(node.inputs[i].defaultValue.serializeToString())
        );
    }
}

QVariant GraphNodeItem::itemChange(GraphicsItemChange change, const QVariant& value) {
    if (change == ItemPositionHasChanged && m_graphScene != nullptr && scene() == m_graphScene) {
        m_graphScene->notifyNodeMoved(m_nodeId, pos());
    }
    return QGraphicsItem::itemChange(change, value);
}

// =============================================================================
// GraphEdgeItem
// =============================================================================
GraphEdgeItem::GraphEdgeItem(
    core::LinkId linkId,
    GraphPortItem* sourcePort,
    GraphPortItem* targetPort
)
    : m_linkId(linkId)
    , m_sourcePort(sourcePort)
    , m_targetPort(targetPort)
    , m_baseColor(sourcePort != nullptr ? portColorForType(sourcePort->dataType()) : QColor(200, 200, 200)) {
    setFlags(ItemIsSelectable);
    setZValue(0.2);
    updateGeometry();
}

QPainterPath GraphEdgeItem::buildBezierPath(const QPointF& p1, const QPointF& p2) {
    QPainterPath path(p1);
    const qreal dx = std::max<qreal>(48.0, std::abs(p2.x() - p1.x()) * 0.52);
    path.cubicTo(
        QPointF(p1.x() + dx, p1.y()),
        QPointF(p2.x() - dx, p2.y()),
        p2
    );
    return path;
}

void GraphEdgeItem::updateGeometry() {
    if (m_sourcePort == nullptr || m_targetPort == nullptr ||
        m_sourcePort->scene() == nullptr || m_targetPort->scene() == nullptr ||
        m_sourcePort->parentNodeItem() == nullptr || m_targetPort->parentNodeItem() == nullptr) {
        return;
    }
    prepareGeometryChange();
    setPath(buildBezierPath(m_sourcePort->pinSceneCenter(), m_targetPort->pinSceneCenter()));
}

void GraphEdgeItem::setActiveHighlight(bool active) {
    if (m_activeHighlight != active) {
        m_activeHighlight = active;
        update();
    }
}

QPainterPath GraphEdgeItem::shape() const {
    QPainterPathStroker stroker;
    stroker.setWidth(10.0);
    return stroker.createStroke(path());
}

void GraphEdgeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) {
    if (painter == nullptr) {
        return;
    }
    QColor strokeColor = m_baseColor;
    qreal penWidth = 2.2;

    if (m_activeHighlight) {
        strokeColor = QColor(98, 240, 132);
        penWidth = 3.5;
    } else if (isSelected()) {
        strokeColor = QColor(245, 165, 58);
        penWidth = 3.2;
    }

    QPen pen(strokeColor, penWidth, Qt::SolidLine, Qt::RoundCap);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path());
}

} // namespace irrcry::editor
