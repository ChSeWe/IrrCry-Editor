#pragma once

#include "core/Types.h"
#include "engine/IrrlichtSceneService.h"

#include <QWidget>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace irrcry::editor {

/**
 * @brief Qt6 Inspector & Benchmark Dock for Jolt 3D & Box2D 2D Physics:
 *        edits RigidBody MotionType, ShapeType, Mass, Friction, Restitution,
 *        Damping, GravityScale, CCD, HalfExtents/Radius, Debug-Draw toggle,
 *        Live Raycast test, and P50/P95/P99 physics profiling metrics.
 */
class PhysicsInspectorPanel final : public QWidget {
    Q_OBJECT

public:
    explicit PhysicsInspectorPanel(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);

    void setSelectedEntity(core::EntityId entityId);
    bool focusTool(const QString& toolId);
    void refreshFromService();
    void refreshMetrics();
    void syncDebugDrawCheckbox();

signals:
    void entityMutated(irrcry::core::EntityId entityId);
    void debugDrawToggled(bool enabled);

private slots:
    void onAttachOrRemoveBodyClicked();
    void onPropertyEdited();
    void onDebugDrawToggled(bool checked);
    void onRaycastTestClicked();
    void onTestImpulseClicked();

private:
    void buildUi();

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    core::EntityId m_selectedEntity;
    bool m_isRefreshing{false};

    QLabel*      m_entityHeaderLabel{nullptr};
    QPushButton* m_attachRemoveBtn{nullptr};
    QWidget*     m_bodyFormContainer{nullptr};

    QComboBox*      m_motionTypeCombo{nullptr};
    QComboBox*      m_shapeTypeCombo{nullptr};
    QDoubleSpinBox* m_massSpin{nullptr};
    QDoubleSpinBox* m_frictionSpin{nullptr};
    QDoubleSpinBox* m_restitutionSpin{nullptr};
    QDoubleSpinBox* m_dampingSpin{nullptr};
    QDoubleSpinBox* m_gravityScaleSpin{nullptr};
    QCheckBox*      m_ccdCheck{nullptr};
    QDoubleSpinBox* m_halfXSpin{nullptr};
    QDoubleSpinBox* m_halfYSpin{nullptr};
    QDoubleSpinBox* m_halfZSpin{nullptr};
    QDoubleSpinBox* m_radiusSpin{nullptr};
    QDoubleSpinBox* m_halfHeightSpin{nullptr};

    QCheckBox*   m_debugDrawCheck{nullptr};
    QPushButton* m_raycastBtn{nullptr};
    QPushButton* m_impulseBtn{nullptr};
    QLabel*      m_raycastResultLabel{nullptr};

    // Telemetry / Benchmark Labels
    QLabel* m_backendLabel{nullptr};
    QLabel* m_timingLabel{nullptr};
    QLabel* m_counts3DLabel{nullptr};
    QLabel* m_counts2DLabel{nullptr};
};

} // namespace irrcry::editor
