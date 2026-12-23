#include "editor/PhysicsInspectorPanel.h"
#include "core/CVarSystem.h"
#include "core/ComponentSystem.h"
#include "core/Logger.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

namespace irrcry::editor {

PhysicsInspectorPanel::PhysicsInspectorPanel(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    buildUi();
    refreshFromService();
    refreshMetrics();
}

void PhysicsInspectorPanel::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    auto* layout = new QVBoxLayout(container);
    layout->setSpacing(8);

    // 1. Selected Entity RigidBody Inspector
    auto* rbGroup = new QGroupBox(QStringLiteral("RigidBody Collider (Jolt 3D)"), container);rbGroup->setObjectName(QStringLiteral("physics.rigidBody"));
    auto* rbLayout = new QVBoxLayout(rbGroup);

    auto* headerRow = new QHBoxLayout();
    m_entityHeaderLabel = new QLabel(QStringLiteral("No Entity Selected"), rbGroup);
    m_entityHeaderLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
    m_attachRemoveBtn = new QPushButton(QStringLiteral("Attach RigidBody"), rbGroup);
    connect(m_attachRemoveBtn, &QPushButton::clicked, this, &PhysicsInspectorPanel::onAttachOrRemoveBodyClicked);
    headerRow->addWidget(m_entityHeaderLabel, 1);
    headerRow->addWidget(m_attachRemoveBtn);
    rbLayout->addLayout(headerRow);

    m_bodyFormContainer = new QWidget(rbGroup);
    auto* form = new QFormLayout(m_bodyFormContainer);
    form->setContentsMargins(0, 4, 0, 0);

    m_motionTypeCombo = new QComboBox(m_bodyFormContainer);
    m_motionTypeCombo->addItem(QStringLiteral("Static"), 0);
    m_motionTypeCombo->addItem(QStringLiteral("Kinematic"), 1);
    m_motionTypeCombo->addItem(QStringLiteral("Dynamic"), 2);
    connect(m_motionTypeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PhysicsInspectorPanel::onPropertyEdited);
    form->addRow(QStringLiteral("Motion Type:"), m_motionTypeCombo);

    m_shapeTypeCombo = new QComboBox(m_bodyFormContainer);
    m_shapeTypeCombo->addItem(QStringLiteral("Box"), 0);
    m_shapeTypeCombo->addItem(QStringLiteral("Sphere"), 1);
    m_shapeTypeCombo->addItem(QStringLiteral("Capsule"), 2);
    connect(m_shapeTypeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PhysicsInspectorPanel::onPropertyEdited);
    form->addRow(QStringLiteral("Collider Shape:"), m_shapeTypeCombo);

    auto makeSpin = [&](double minV, double maxV, double step, double val) {
        auto* s = new QDoubleSpinBox(m_bodyFormContainer);
        s->setRange(minV, maxV);
        s->setSingleStep(step);
        s->setDecimals(3);
        s->setValue(val);
        connect(s, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this, &PhysicsInspectorPanel::onPropertyEdited);
        return s;
    };

    m_massSpin = makeSpin(0.05, 50000.0, 0.5, 1.0);
    m_frictionSpin = makeSpin(0.0, 2.0, 0.05, 0.5);
    m_restitutionSpin = makeSpin(0.0, 1.0, 0.05, 0.2);
    m_dampingSpin = makeSpin(0.0, 10.0, 0.05, 0.05);
    m_gravityScaleSpin = makeSpin(-5.0, 10.0, 0.1, 1.0);

    form->addRow(QStringLiteral("Mass (kg):"), m_massSpin);
    form->addRow(QStringLiteral("Friction:"), m_frictionSpin);
    form->addRow(QStringLiteral("Restitution:"), m_restitutionSpin);
    form->addRow(QStringLiteral("Linear Damping:"), m_dampingSpin);
    form->addRow(QStringLiteral("Gravity Scale:"), m_gravityScaleSpin);

    m_ccdCheck = new QCheckBox(QStringLiteral("Continuous Collision Detection (CCD)"), m_bodyFormContainer);
    connect(m_ccdCheck, &QCheckBox::toggled, this, &PhysicsInspectorPanel::onPropertyEdited);
    form->addRow(m_ccdCheck);

    m_halfXSpin = makeSpin(0.05, 250.0, 0.1, 0.5);
    m_halfYSpin = makeSpin(0.05, 250.0, 0.1, 0.5);
    m_halfZSpin = makeSpin(0.05, 250.0, 0.1, 0.5);
    m_radiusSpin = makeSpin(0.05, 100.0, 0.1, 0.5);
    m_halfHeightSpin = makeSpin(0.05, 100.0, 0.1, 0.5);

    auto* extentsRow = new QHBoxLayout();
    extentsRow->addWidget(m_halfXSpin);
    extentsRow->addWidget(m_halfYSpin);
    extentsRow->addWidget(m_halfZSpin);
    form->addRow(QStringLiteral("HalfExtents XYZ:"), extentsRow);
    form->addRow(QStringLiteral("Sphere/Cap Radius:"), m_radiusSpin);
    form->addRow(QStringLiteral("Capsule HalfHeight:"), m_halfHeightSpin);

    m_impulseBtn = new QPushButton(QStringLiteral("Apply Jump Impulse (+6 Y)"), m_bodyFormContainer);
    connect(m_impulseBtn, &QPushButton::clicked, this, &PhysicsInspectorPanel::onTestImpulseClicked);
    form->addRow(m_impulseBtn);

    rbLayout->addWidget(m_bodyFormContainer);
    layout->addWidget(rbGroup);

    // 2. Debug-Draw & Raycast Verification Group
    auto* debugGroup = new QGroupBox(QStringLiteral("Debug Overlay & Queries"), container);debugGroup->setObjectName(QStringLiteral("physics.debugQueries"));
    auto* debugLayout = new QVBoxLayout(debugGroup);

    m_debugDrawCheck = new QCheckBox(QStringLiteral("Wireframe Physics Debug-Draw (3D + 2D)"), debugGroup);
    m_debugDrawCheck->setChecked(core::CVarSystem::instance().getBool("r_physicsDebugDraw", false));
    connect(m_debugDrawCheck, &QCheckBox::toggled, this, &PhysicsInspectorPanel::onDebugDrawToggled);
    debugLayout->addWidget(m_debugDrawCheck);

    m_raycastBtn = new QPushButton(QStringLiteral("Raycast Down from Selected / Origin"), debugGroup);
    connect(m_raycastBtn, &QPushButton::clicked, this, &PhysicsInspectorPanel::onRaycastTestClicked);
    debugLayout->addWidget(m_raycastBtn);

    m_raycastResultLabel = new QLabel(QStringLiteral("Raycast: --"), debugGroup);
    m_raycastResultLabel->setWordWrap(true);
    debugLayout->addWidget(m_raycastResultLabel);

    layout->addWidget(debugGroup);

    // 3. Real-Time Physics Telemetry & Benchmark
    auto* metricsGroup = new QGroupBox(QStringLiteral("Fixed-Timestep Solver Telemetry (1/60s)"), container);metricsGroup->setObjectName(QStringLiteral("physics.telemetry"));
    auto* metricsLayout = new QFormLayout(metricsGroup);

    m_backendLabel = new QLabel(QStringLiteral("--"), metricsGroup);
    m_timingLabel = new QLabel(QStringLiteral("P50: -- | P95: -- | P99: --"), metricsGroup);
    m_counts3DLabel = new QLabel(QStringLiteral("3D: --"), metricsGroup);
    m_counts2DLabel = new QLabel(QStringLiteral("2D: --"), metricsGroup);

    metricsLayout->addRow(QStringLiteral("Backends:"), m_backendLabel);
    metricsLayout->addRow(QStringLiteral("Step ms:"), m_timingLabel);
    metricsLayout->addRow(QStringLiteral("Jolt / 3D:"), m_counts3DLabel);
    metricsLayout->addRow(QStringLiteral("Box2D / 2D:"), m_counts2DLabel);

    layout->addWidget(metricsGroup);
    layout->addStretch(1);

    scroll->setWidget(container);
    root->addWidget(scroll);
}

bool PhysicsInspectorPanel::focusTool(const QString& toolId) {
    if (toolId.isEmpty()) return false;
    if (auto* target = findChild<QWidget*>(toolId)) {
        target->setFocusPolicy(Qt::StrongFocus);
        target->setFocus(Qt::OtherFocusReason);
        return true;
    }
    return false;
}

void PhysicsInspectorPanel::setSelectedEntity(core::EntityId entityId) {
    m_selectedEntity = entityId;
    refreshFromService();
}

void PhysicsInspectorPanel::refreshFromService() {
    if (m_entityHeaderLabel == nullptr || m_attachRemoveBtn == nullptr || m_bodyFormContainer == nullptr ||
        m_motionTypeCombo == nullptr || m_shapeTypeCombo == nullptr || m_massSpin == nullptr ||
        m_frictionSpin == nullptr || m_restitutionSpin == nullptr || m_dampingSpin == nullptr ||
        m_gravityScaleSpin == nullptr || m_ccdCheck == nullptr || m_halfXSpin == nullptr ||
        m_halfYSpin == nullptr || m_halfZSpin == nullptr || m_radiusSpin == nullptr ||
        m_halfHeightSpin == nullptr) {
        return;
    }

    m_isRefreshing = true;

    const bool hasEntity = (m_sceneService != nullptr && m_selectedEntity.isValid());
    if (!hasEntity) {
        m_entityHeaderLabel->setText(QStringLiteral("No Entity Selected"));
        m_attachRemoveBtn->setEnabled(false);
        m_attachRemoveBtn->setText(QStringLiteral("Attach RigidBody"));
        m_bodyFormContainer->setEnabled(false);
        m_isRefreshing = false;
        return;
    }

    const auto entOpt = m_sceneService->getEntity(m_selectedEntity);
    if (!entOpt) {
        m_entityHeaderLabel->setText(QStringLiteral("Missing Entity #%1").arg(m_selectedEntity.value));
        m_attachRemoveBtn->setEnabled(false);
        m_attachRemoveBtn->setText(QStringLiteral("Attach RigidBody"));
        m_bodyFormContainer->setEnabled(false);
        m_isRefreshing = false;
        return;
    }
    m_entityHeaderLabel->setText(
        QStringLiteral("%1 (#%2)").arg(QString::fromStdString(entOpt->name)).arg(m_selectedEntity.value)
    );
    m_attachRemoveBtn->setEnabled(true);

    const auto* rb = m_sceneService->components().findComponent<core::RigidBodyComponent>(m_selectedEntity);
    if (rb == nullptr) {
        m_attachRemoveBtn->setText(QStringLiteral("Attach RigidBody"));
        m_bodyFormContainer->setEnabled(false);
        m_isRefreshing = false;
        return;
    }

    m_attachRemoveBtn->setText(QStringLiteral("Remove RigidBody"));
    m_bodyFormContainer->setEnabled(true);

    const QSignalBlocker b1(m_motionTypeCombo);
    const QSignalBlocker b2(m_shapeTypeCombo);
    const QSignalBlocker b3(m_massSpin);
    const QSignalBlocker b4(m_frictionSpin);
    const QSignalBlocker b5(m_restitutionSpin);
    const QSignalBlocker b6(m_dampingSpin);
    const QSignalBlocker b7(m_gravityScaleSpin);
    const QSignalBlocker b8(m_ccdCheck);
    const QSignalBlocker b9(m_halfXSpin);
    const QSignalBlocker b10(m_halfYSpin);
    const QSignalBlocker b11(m_halfZSpin);
    const QSignalBlocker b12(m_radiusSpin);
    const QSignalBlocker b13(m_halfHeightSpin);

    const int mt = rb->isStatic ? 0 : std::clamp(rb->motionType, 0, 2);
    m_motionTypeCombo->setCurrentIndex(mt);
    m_shapeTypeCombo->setCurrentIndex(std::clamp(rb->shapeType, 0, 2));
    m_massSpin->setValue(rb->mass);
    m_frictionSpin->setValue(rb->friction);
    m_restitutionSpin->setValue(rb->restitution);
    m_dampingSpin->setValue(rb->linearDamping);
    m_gravityScaleSpin->setValue(rb->useGravity ? rb->gravityScale : 0.0f);
    m_ccdCheck->setChecked(rb->ccdEnabled);
    m_halfXSpin->setValue(rb->halfExtents.x);
    m_halfYSpin->setValue(rb->halfExtents.y);
    m_halfZSpin->setValue(rb->halfExtents.z);
    m_radiusSpin->setValue(rb->radius);
    m_halfHeightSpin->setValue(rb->halfHeight);

    m_isRefreshing = false;
}

void PhysicsInspectorPanel::refreshMetrics() {
    if (m_sceneService == nullptr || m_backendLabel == nullptr || m_timingLabel == nullptr ||
        m_counts3DLabel == nullptr || m_counts2DLabel == nullptr) {
        return;
    }
    const auto& pb = m_sceneService->physicsBridge();
    const physics::PhysicsStepMetrics m = pb.module().collectMetrics();
    const std::size_t total3D = pb.world3D().allBodyStates().size();
    const std::size_t total2D = pb.world2D().allBodyStates().size();

    m_backendLabel->setText(QStringLiteral("3D: %1 | 2D: %2")
        .arg(QString::fromStdString(m.backend3D))
        .arg(QString::fromStdString(m.backend2D)));

    m_timingLabel->setText(QStringLiteral("last %1 | P50 %2 | P95 %3 | P99 %4")
        .arg(m.lastStepMs, 0, 'f', 3)
        .arg(m.p50StepMs, 0, 'f', 3)
        .arg(m.p95StepMs, 0, 'f', 3)
        .arg(m.p99StepMs, 0, 'f', 3));

    m_counts3DLabel->setText(QStringLiteral("Bodies: %1 (Active %2, Sleep %3) | Pairs %4 | Contacts %5")
        .arg(total3D)
        .arg(m.activeBodies3D)
        .arg(m.sleepingBodies3D)
        .arg(m.broadphasePairs)
        .arg(m.contactPoints));

    m_counts2DLabel->setText(QStringLiteral("Bodies: %1 (Active %2)")
        .arg(total2D)
        .arg(m.activeBodies2D));
}

void PhysicsInspectorPanel::syncDebugDrawCheckbox() {
    if (m_debugDrawCheck == nullptr) return;
    const QSignalBlocker blocker(m_debugDrawCheck);
    m_debugDrawCheck->setChecked(core::CVarSystem::instance().getBool("r_physicsDebugDraw", false));
}

void PhysicsInspectorPanel::onAttachOrRemoveBodyClicked() {
    if (m_sceneService == nullptr || !m_selectedEntity.isValid()) return;
    auto& comps = m_sceneService->components();
    if (comps.findComponent<core::RigidBodyComponent>(m_selectedEntity) != nullptr) {
        comps.removeComponent(m_selectedEntity, core::ComponentKind::RigidBody);
    } else {
        // ComponentRegistry has no getOrAdd; addComponent returns the existing
        // component when present (same semantics).
        auto* rb = comps.addComponent<core::RigidBodyComponent>(m_selectedEntity);
        if (rb == nullptr) return;
        rb->isStatic = false;
        rb->motionType = 2;
        rb->shapeType = 0;
        rb->mass = 2.0f;
        rb->friction = 0.5f;
        rb->restitution = 0.25f;
    }
    refreshFromService();
    emit entityMutated(m_selectedEntity);
}

void PhysicsInspectorPanel::onPropertyEdited() {
    if (m_isRefreshing || m_sceneService == nullptr || !m_selectedEntity.isValid() ||
        m_motionTypeCombo == nullptr || m_shapeTypeCombo == nullptr || m_massSpin == nullptr ||
        m_frictionSpin == nullptr || m_restitutionSpin == nullptr || m_dampingSpin == nullptr ||
        m_gravityScaleSpin == nullptr || m_ccdCheck == nullptr || m_halfXSpin == nullptr ||
        m_halfYSpin == nullptr || m_halfZSpin == nullptr || m_radiusSpin == nullptr ||
        m_halfHeightSpin == nullptr) {
        return;
    }
    auto* rb = m_sceneService->components().findComponent<core::RigidBodyComponent>(m_selectedEntity);
    if (rb == nullptr) return;

    const QVariant mtVar = m_motionTypeCombo->currentData();
    const QVariant stVar = m_shapeTypeCombo->currentData();
    const int mt = mtVar.isValid() ? mtVar.toInt() : 2;
    rb->motionType = mt;
    rb->isStatic = (mt == 0);
    rb->shapeType = stVar.isValid() ? stVar.toInt() : 0;
    rb->mass = static_cast<float>(m_massSpin->value());
    rb->friction = static_cast<float>(m_frictionSpin->value());
    rb->restitution = static_cast<float>(m_restitutionSpin->value());
    rb->linearDamping = static_cast<float>(m_dampingSpin->value());
    rb->gravityScale = static_cast<float>(m_gravityScaleSpin->value());
    rb->useGravity = (rb->gravityScale != 0.0f);
    rb->ccdEnabled = m_ccdCheck->isChecked();
    rb->halfExtents = {
        static_cast<float>(m_halfXSpin->value()),
        static_cast<float>(m_halfYSpin->value()),
        static_cast<float>(m_halfZSpin->value())
    };
    rb->radius = static_cast<float>(m_radiusSpin->value());
    rb->halfHeight = static_cast<float>(m_halfHeightSpin->value());

    emit entityMutated(m_selectedEntity);
}

void PhysicsInspectorPanel::onDebugDrawToggled(bool checked) {
    core::CVarSystem::instance().setBool("r_physicsDebugDraw", checked);
    emit debugDrawToggled(checked);
}

void PhysicsInspectorPanel::onRaycastTestClicked() {
    if (m_sceneService == nullptr || m_raycastResultLabel == nullptr) return;
    core::Vec3 origin{0.0f, 10.0f, 0.0f};
    if (m_selectedEntity.isValid()) {
        if (auto pos = m_sceneService->getEntityPosition(m_selectedEntity)) {
            origin = {pos->x, pos->y + 5.0f, pos->z};
        }
    }
    const auto hit = m_sceneService->raycastPhysics3D(origin, {0.0f, -1.0f, 0.0f}, 120.0f);
    if (hit.hit) {
        m_raycastResultLabel->setText(
            QStringLiteral("HIT Entity #%1 @ (%2, %3, %4) dist=%5m")
                .arg(hit.entityId.value)
                .arg(hit.point.x, 0, 'f', 2)
                .arg(hit.point.y, 0, 'f', 2)
                .arg(hit.point.z, 0, 'f', 2)
                .arg(hit.distance, 0, 'f', 2)
        );
    } else {
        m_raycastResultLabel->setText(QStringLiteral("Raycast: No hit within 120m (start Play to populate world)."));
    }
}

void PhysicsInspectorPanel::onTestImpulseClicked() {
    if (m_sceneService == nullptr || !m_selectedEntity.isValid()) return;
    if (m_sceneService->applyPhysicsImpulse(m_selectedEntity, {0.0f, 6.0f, 0.0f})) {
        core::Logger::instance().info("Applied +6Y impulse to Entity #" + std::to_string(m_selectedEntity.value));
    }
}

} // namespace irrcry::editor
