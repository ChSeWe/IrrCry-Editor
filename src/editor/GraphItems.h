#pragma once

#include "core/Types.h"
#include "graph/GraphModel.h"

#include <QColor>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QRectF>
#include <QString>

#include <vector>

namespace irrcry::editor {

class GraphEditorScene;
class GraphNodeItem;

[[nodiscard]] QColor portColorForType(core::PortDataType type);
[[nodiscard]] QColor categoryHeaderColor(const QString& category);

/**
 * @brief Visual port pin item attached to a GraphNodeItem.
 */
class GraphPortItem final : public QGraphicsItem {
public:
    enum { Type = UserType + 101 };

    GraphPortItem(
        const graph::GraphPort& port,
        GraphNodeItem* parentNode
    );

    [[nodiscard]] int type() const override { return Type; }
    [[nodiscard]] QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    [[nodiscard]] core::PortId portId() const noexcept { return m_portId; }
    [[nodiscard]] core::NodeId nodeId() const noexcept { return m_nodeId; }
    [[nodiscard]] core::PortDataType dataType() const noexcept { return m_dataType; }
    [[nodiscard]] core::PortDirection direction() const noexcept { return m_direction; }
    [[nodiscard]] const QString& portName() const noexcept { return m_name; }
    [[nodiscard]] GraphNodeItem* parentNodeItem() const noexcept { return m_parentNode; }

    void setDefaultValueText(const QString& text);
    void setConnected(bool connected);
    [[nodiscard]] QPointF pinSceneCenter() const;

    static constexpr qreal kPinRadius = 5.5;
    static constexpr qreal kRowHeight = 22.0;

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override;

private:
    GraphNodeItem* m_parentNode{nullptr};
    core::PortId m_portId;
    core::NodeId m_nodeId;
    core::PortDataType m_dataType{core::PortDataType::Exec};
    core::PortDirection m_direction{core::PortDirection::Input};
    QString m_name;
    QString m_defaultValueText;
    bool m_connected{false};
    bool m_hovered{false};
};

/**
 * @brief Visual node card item hosting title header, entity badge, breakpoint marker,
 *        paused-debugger state, and typed input/output ports.
 */
class GraphNodeItem final : public QGraphicsItem {
public:
    enum { Type = UserType + 102 };

    GraphNodeItem(const graph::GraphNode& node, GraphEditorScene* graphScene);

    [[nodiscard]] int type() const override { return Type; }
    [[nodiscard]] QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    [[nodiscard]] core::NodeId nodeId() const noexcept { return m_nodeId; }
    [[nodiscard]] const QString& nodeTypeId() const noexcept { return m_typeId; }
    [[nodiscard]] core::ModuleId moduleId() const noexcept { return m_moduleId; }
    [[nodiscard]] const std::vector<GraphPortItem*>& inputPorts() const noexcept { return m_inputPorts; }
    [[nodiscard]] const std::vector<GraphPortItem*>& outputPorts() const noexcept { return m_outputPorts; }
    [[nodiscard]] GraphPortItem* findPortItem(core::PortId portId) const;

    void setTargetEntityId(core::EntityId entityId);
    void setActiveHighlight(bool active);
    void setHasBreakpoint(bool enabled);
    void setPausedHere(bool paused);
    void refreshPortValues(const graph::GraphNode& node);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;

private:
    void buildPorts(const graph::GraphNode& node);

    GraphEditorScene* m_graphScene{nullptr};
    core::NodeId m_nodeId;
    QString m_typeId;
    QString m_title;
    QString m_category;
    core::EntityId m_targetEntityId;
    core::ModuleId m_moduleId;
    bool m_activeHighlight{false};
    bool m_hasBreakpoint{false};
    bool m_pausedHere{false};

    qreal m_width{228.0};
    qreal m_height{80.0};

    std::vector<GraphPortItem*> m_inputPorts;
    std::vector<GraphPortItem*> m_outputPorts;
};

/**
 * @brief Cubic Bezier wire connecting an output GraphPortItem to an input GraphPortItem.
 */
class GraphEdgeItem final : public QGraphicsPathItem {
public:
    enum { Type = UserType + 103 };

    GraphEdgeItem(
        core::LinkId linkId,
        GraphPortItem* sourcePort,
        GraphPortItem* targetPort
    );

    [[nodiscard]] int type() const override { return Type; }
    [[nodiscard]] core::LinkId linkId() const noexcept { return m_linkId; }
    [[nodiscard]] GraphPortItem* sourcePort() const noexcept { return m_sourcePort; }
    [[nodiscard]] GraphPortItem* targetPort() const noexcept { return m_targetPort; }

    void updateGeometry();
    void setActiveHighlight(bool active);
    [[nodiscard]] QPainterPath shape() const override;

    static QPainterPath buildBezierPath(const QPointF& p1, const QPointF& p2);

protected:
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    core::LinkId m_linkId;
    GraphPortItem* m_sourcePort{nullptr};
    GraphPortItem* m_targetPort{nullptr};
    QColor m_baseColor;
    bool m_activeHighlight{false};
};

} // namespace irrcry::editor
