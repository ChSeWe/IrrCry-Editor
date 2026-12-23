#pragma once

#include "core/Types.h"
#include "engine/CameraController.h"
#include "engine/IrrlichtSceneService.h"
#include "engine/TerrainService.h"
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
#include "diagnostics/OpenGlTimestampQueries.h"
#endif

#include <QElapsedTimer>
#include <QPointF>
#include <QSet>
#include <QSize>
#include <QTimer>
#include <QWidget>

class QDragEnterEvent;
class QDropEvent;

namespace irr {
class IrrlichtDevice;
namespace video {
class IVideoDriver;
}
namespace scene {
class ICameraSceneNode;
class ISceneManager;
}
} // namespace irr

namespace irrcry::editor {

/**
 * @brief Native HWND-backed Qt6 widget hosting Irrlicht 1.8.5 with Single / Quad Multi-Viewport,
 *        raycast picking, interactive 3D Transform Gizmos + Grid/Angle Snap,
 *        Terrain heightfield brush sculpting, CameraController, HUD & Profiler overlays.
 */
class IrrViewportWidget final : public QWidget {
    Q_OBJECT

public:
    explicit IrrViewportWidget(
        engine::IrrlichtSceneService* sceneService,
        QWidget* parent = nullptr
    );
    ~IrrViewportWidget() override;

    IrrViewportWidget(const IrrViewportWidget&) = delete;
    IrrViewportWidget& operator=(const IrrViewportWidget&) = delete;

    [[nodiscard]] QPaintEngine* paintEngine() const override { return nullptr; }
    [[nodiscard]] bool isInitialized() const noexcept { return m_device != nullptr; }

    [[nodiscard]] bool isGridVisible() const noexcept { return m_showGrid; }
    void setGridVisible(bool visible);

    [[nodiscard]] bool isDemoSpinEnabled() const noexcept { return m_demoSpinEnabled; }
    void setDemoSpinEnabled(bool enabled);

    [[nodiscard]] bool isMultiViewportEnabled() const noexcept { return m_multiViewport; }
    void setMultiViewportEnabled(bool enabled);

    void setSnapSettings(bool gridSnap, bool angleSnap);
    void setTerrainSculptConfig(
        bool active,
        engine::TerrainBrushMode mode,
        float radius,
        float strength
    );

    void setSelectedEntity(core::EntityId entityId);
    void setGizmoMode(engine::GizmoMode mode);
    void focusOnEntity(core::EntityId entityId);
    void resetCamera();

signals:
    void sceneInitialized();
    void entityPicked(irrcry::core::EntityId entityId);
    void entityLiveDragged(irrcry::core::EntityId entityId);
    void entityTransformCommitted(
        irrcry::core::EntityId entityId,
        const irrcry::core::Transform& oldTransform,
        const irrcry::core::Transform& newTransform
    );
    void deleteSelectedRequested();
    void gizmoModeRequested(irrcry::engine::GizmoMode mode);
    void statsUpdated(double fps, int physicalWidth, int physicalHeight);
    /** Wall-clock frame interval and CPU time spent submitting the current Irrlicht frame. */
    void frameTimeUpdated(double frameIntervalMs, double renderCpuMs, quint64 triangles);
    /** Asynchronous GPU timestamp result for the originating viewport frame. */
    void gpuTimingUpdated(quint64 frameId, double gpuMs);
    void cameraMoved(float x, float y, float z);
    void viewportInitialized(const QString& driverName);
    void assetDropped(const QString& filePath, const QString& assetTag, const QString& assetName, float worldX, float worldY, float worldZ);
    /** Full v1 drop metadata for registry/plugin-aware spawners. */
    void assetDroppedDetailed(const QString& guid, const QString& assetTag, const QString& filePath,
                              const QString& pluginId, const QString& assetName,
                              float worldX, float worldY, float worldZ);

protected:
    bool event(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void renderFrame();

private:
    void ensureInitialized();
    void shutdownIrrlicht();
    void syncViewportSize();
    void renderScene(bool emitTelemetry);
    void updateOrthoCameras(int subW, int subH);
    void drawEditorGrid() const;
    void drawViewportOverlays() const;
    void emitCameraPosition();
    void applyTerrainBrushAtScreenPos(int physX, int physY);

    [[nodiscard]] irr::scene::ICameraSceneNode* cameraForScreenPoint(int physX, int physY) const;
    [[nodiscard]] QSize computePhysicalSize() const;

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    engine::CameraController      m_cameraController;

    irr::IrrlichtDevice*          m_device{nullptr};
    irr::video::IVideoDriver*     m_driver{nullptr};
    irr::scene::ISceneManager*    m_smgr{nullptr};
    irr::scene::ICameraSceneNode* m_camera{nullptr};
    irr::scene::ICameraSceneNode* m_topCamera{nullptr};
    irr::scene::ICameraSceneNode* m_frontCamera{nullptr};
    irr::scene::ICameraSceneNode* m_leftCamera{nullptr};

    QTimer        m_renderTimer;
    QElapsedTimer m_frameTimer;
    QElapsedTimer m_fpsTimer;
    int           m_fpsFrameCount{0};

    QSize m_lastPhysicalSize{0, 0};
    WId   m_boundWinId{0};
    bool  m_initAttempted{false};
    bool  m_inRenderFrame{false};
    bool  m_shuttingDown{false};
    bool  m_showGrid{true};
    bool  m_demoSpinEnabled{false};
    bool  m_multiViewport{false};
    bool  m_gridSnapEnabled{false};
    bool  m_angleSnapEnabled{false};

    bool                     m_terrainSculptActive{false};
    engine::TerrainBrushMode m_terrainBrushMode{engine::TerrainBrushMode::Raise};
    float                    m_terrainBrushRadius{7.0f};
    float                    m_terrainBrushStrength{0.35f};
    bool                     m_terrainDragging{false};

    core::EntityId    m_selectedEntity;
    engine::GizmoMode m_gizmoMode{engine::GizmoMode::Select};
    engine::GizmoAxis m_hotGizmoAxis{engine::GizmoAxis::None};
    engine::GizmoAxis m_dragGizmoAxis{engine::GizmoAxis::None};
    bool              m_gizmoDragging{false};
    core::Transform   m_dragStartTransform;

    bool      m_orbitActive{false};
    bool      m_panActive{false};
    bool      m_leftPressCandidate{false};
    QPointF   m_lastMousePos;
    QPointF   m_leftPressPos;
    QSet<int> m_pressedKeys;
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    diagnostics::OpenGlTimestampQueries m_gpuTimestampQueries;
    std::uint64_t m_gpuFrameId{0};
    bool m_gpuQueryInitAttempted{false};
#endif
};

} // namespace irrcry::editor
