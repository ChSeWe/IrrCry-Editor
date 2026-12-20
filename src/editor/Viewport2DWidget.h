#pragma once

#include "core/Types.h"
#include "engine/IrrlichtSceneService.h"

#include <QHash>
#include <QPixmap>
#include <QPoint>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <vector>

namespace irrcry::editor {

enum class Viewport2DTool : int {
    SelectAndDrag = 0,
    PaintGrassAutoTile = 1,
    PaintOneWayPlatform = 2,
    PaintSolidStone = 3,
    PaintHazardLava = 4,
    EraseTile = 5,
    TestNavPath = 6
};

/**
 * @brief Native pixel-space 2D Viewport (Godot 2D + Unity 2D URP features):
 *        Parallax2D, TileMap 4-bit Auto-Tiling, One-Way Platforms, Sprite2D 9-Slice/Bones,
 *        PointLight2D + LightOccluder2D shadows, YSort draw order, Pixel-Perfect snap,
 *        UI Control preview, and NavigationServer2D A* path overlay.
 */
class Viewport2DWidget final : public QWidget {
    Q_OBJECT

public:
    explicit Viewport2DWidget(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);
    ~Viewport2DWidget() override;

    void setSelectedNode2D(core::Node2DId id);
    void setTool(Viewport2DTool tool);
    [[nodiscard]] Viewport2DTool activeTool() const noexcept { return m_tool; }
    void setShowNavOverlay(bool visible);
    void setShowLighting(bool visible);
    void resetCameraView();

signals:
    void node2DPicked(irrcry::core::Node2DId id);
    void node2DMoved(irrcry::core::Node2DId id);
    void tileMapModified();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    [[nodiscard]] core::Vec2 screenToWorldPx(const QPointF& p) const;
    [[nodiscard]] QPointF worldPxToScreen(const core::Vec2& w) const;
    void applyTileBrushAt(const QPointF& screenPos);

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    core::Node2DId m_selectedId;
    Viewport2DTool m_tool{Viewport2DTool::SelectAndDrag};

    core::Vec2 m_panOffsetPx{40.0f, 30.0f};
    float m_zoom{1.0f};

    bool m_draggingNode{false};
    bool m_panning{false};
    bool m_paintingTiles{false};
    QPointF m_lastMousePos;
    core::Vec2 m_dragStartNodePosPx{};
    core::Vec2 m_dragStartWorldPx{};

    bool m_showNavOverlay{true};
    bool m_showLighting{true};
    core::Vec2 m_navGoalPx{780.0f, 360.0f};
    std::vector<core::Vec2> m_previewNavPath;

    QHash<QString, QPixmap> m_spritePixmapCache;
    QTimer m_refreshTimer;
};

} // namespace irrcry::editor
