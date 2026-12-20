#include "editor/TerrainEnvDock.h"
#include "core/CVarSystem.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace irrcry::editor {

TerrainEnvDock::TerrainEnvDock(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs);

    buildTerrainTab();
    buildEnvironmentTab();
    buildProfilerCVarTab();

    refreshFromService();
}

void TerrainEnvDock::buildTerrainTab() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(6);

    m_terrainVisibleCheck = new QCheckBox(QStringLiteral("Show Dynamic Heightfield Terrain (128x128m)"), page);
    connect(m_terrainVisibleCheck, &QCheckBox::toggled, this, &TerrainEnvDock::onTerrainVisibilityToggled);
    layout->addWidget(m_terrainVisibleCheck);

    auto* presetRow = new QHBoxLayout();
    m_genHillsButton = new QPushButton(QStringLiteral("Generate Hills"), page);
    m_flattenButton = new QPushButton(QStringLiteral("Flatten (0m)"), page);
    connect(m_genHillsButton, &QPushButton::clicked, this, &TerrainEnvDock::onGenerateHillsClicked);
    connect(m_flattenButton, &QPushButton::clicked, this, &TerrainEnvDock::onFlattenTerrainClicked);
    presetRow->addWidget(m_genHillsButton);
    presetRow->addWidget(m_flattenButton);
    layout->addLayout(presetRow);

    auto* brushGroup = new QGroupBox(QStringLiteral("Heightfield & Texture Paint Brush"), page);
    auto* form = new QFormLayout(brushGroup);

    m_sculptEnableCheck = new QCheckBox(QStringLiteral("Enable Viewport Sculpt (LMB Drag)"), brushGroup);
    connect(m_sculptEnableCheck, &QCheckBox::toggled, this, &TerrainEnvDock::terrainSculptModeChanged);
    form->addRow(m_sculptEnableCheck);

    m_brushModeCombo = new QComboBox(brushGroup);
    m_brushModeCombo->addItem(QStringLiteral("Raise Height"), static_cast<int>(engine::TerrainBrushMode::Raise));
    m_brushModeCombo->addItem(QStringLiteral("Lower Height"), static_cast<int>(engine::TerrainBrushMode::Lower));
    m_brushModeCombo->addItem(QStringLiteral("Smooth"), static_cast<int>(engine::TerrainBrushMode::Smooth));
    m_brushModeCombo->addItem(QStringLiteral("Flatten (0m)"), static_cast<int>(engine::TerrainBrushMode::Flatten));
    m_brushModeCombo->addItem(QStringLiteral("Paint Layer: Rock"), static_cast<int>(engine::TerrainBrushMode::PaintRock));
    m_brushModeCombo->addItem(QStringLiteral("Paint Layer: Sand"), static_cast<int>(engine::TerrainBrushMode::PaintSand));
    m_brushModeCombo->addItem(QStringLiteral("Paint Layer: Grass"), static_cast<int>(engine::TerrainBrushMode::PaintGrass));
    form->addRow(QStringLiteral("Brush:"), m_brushModeCombo);

    m_radiusSpin = new QDoubleSpinBox(brushGroup);
    m_radiusSpin->setRange(1.0, 32.0);
    m_radiusSpin->setValue(7.0);
    m_radiusSpin->setSingleStep(1.0);
    form->addRow(QStringLiteral("Radius (m):"), m_radiusSpin);

    m_strengthSpin = new QDoubleSpinBox(brushGroup);
    m_strengthSpin->setRange(0.05, 5.0);
    m_strengthSpin->setValue(0.35);
    m_strengthSpin->setSingleStep(0.05);
    form->addRow(QStringLiteral("Strength:"), m_strengthSpin);

    layout->addWidget(brushGroup);
    layout->addStretch(1);
    m_tabs->addTab(page, QStringLiteral("Terrain"));
}

void TerrainEnvDock::buildEnvironmentTab() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);

    auto* envGroup = new QGroupBox(QStringLiteral("Environment & Time of Day"), page);
    auto* form = new QFormLayout(envGroup);

    auto* todRow = new QHBoxLayout();
    m_todSlider = new QSlider(Qt::Horizontal, envGroup);
    m_todSlider->setRange(0, 240); // 0.0 .. 24.0h in 0.1 steps
    m_todValueLabel = new QLabel(QStringLiteral("13.5 h"), envGroup);
    connect(m_todSlider, &QSlider::valueChanged, this, &TerrainEnvDock::onEnvironmentUiChanged);
    todRow->addWidget(m_todSlider, 1);
    todRow->addWidget(m_todValueLabel);
    form->addRow(QStringLiteral("Time of Day:"), todRow);

    m_fogCheck = new QCheckBox(QStringLiteral("Enable Distance Fog"), envGroup);
    m_fogCheck->setChecked(true);
    connect(m_fogCheck, &QCheckBox::toggled, this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(m_fogCheck);

    m_fogEndSpin = new QDoubleSpinBox(envGroup);
    m_fogEndSpin->setRange(20.0, 600.0);
    m_fogEndSpin->setValue(140.0);
    connect(m_fogEndSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Fog End Dist:"), m_fogEndSpin);

    m_windXSpin = new QDoubleSpinBox(envGroup);
    m_windXSpin->setRange(-25.0, 25.0);
    m_windXSpin->setValue(1.5);
    connect(m_windXSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Wind X:"), m_windXSpin);

    m_windZSpin = new QDoubleSpinBox(envGroup);
    m_windZSpin->setRange(-25.0, 25.0);
    m_windZSpin->setValue(0.5);
    connect(m_windZSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Wind Z:"), m_windZSpin);

    layout->addWidget(envGroup);
    layout->addStretch(1);
    m_tabs->addTab(page, QStringLiteral("Environment"));
}

void TerrainEnvDock::buildProfilerCVarTab() {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);

    auto* perfGroup = new QGroupBox(QStringLiteral("Viewport Profiler (r_profiler)"), page);
    auto* perfForm = new QFormLayout(perfGroup);
    m_perfFpsLabel = new QLabel(QStringLiteral("-"), perfGroup);
    m_perfPrimsLabel = new QLabel(QStringLiteral("-"), perfGroup);
    m_perfEntitiesLabel = new QLabel(QStringLiteral("-"), perfGroup);
    m_perfAudioLabel = new QLabel(QStringLiteral("-"), perfGroup);
    perfForm->addRow(QStringLiteral("FPS:"), m_perfFpsLabel);
    perfForm->addRow(QStringLiteral("Triangles Drawn:"), m_perfPrimsLabel);
    perfForm->addRow(QStringLiteral("Scene Entities:"), m_perfEntitiesLabel);
    perfForm->addRow(QStringLiteral("Audio Backend:"), m_perfAudioLabel);
    layout->addWidget(perfGroup);

    m_cvarTable = new QTableWidget(0, 3, page);
    m_cvarTable->setHorizontalHeaderLabels({QStringLiteral("CVar"), QStringLiteral("Value"), QStringLiteral("Description")});
    m_cvarTable->horizontalHeader()->setStretchLastSection(true);
    m_cvarTable->verticalHeader()->setVisible(false);
    connect(m_cvarTable, &QTableWidget::itemChanged, this, &TerrainEnvDock::onCVarCellChanged);
    layout->addWidget(m_cvarTable, 1);

    populateCVarTable();
    m_tabs->addTab(page, QStringLiteral("Profiler / CVars"));
}

void TerrainEnvDock::populateCVarTable() {
    if (m_cvarTable == nullptr) return;
    m_isRefreshing = true;
    const auto all = core::CVarSystem::instance().allCVars();
    m_cvarTable->setRowCount(static_cast<int>(all.size()));
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
        const auto& c = all[static_cast<std::size_t>(i)];
        auto* nameItem = new QTableWidgetItem(QString::fromStdString(c.name));
        nameItem->setFlags(nameItem->flags() & ~Qt::ItemIsEditable);
        auto* valItem = new QTableWidgetItem(QString::fromStdString(core::CVarSystem::instance().formatValue(c.name)));
        auto* descItem = new QTableWidgetItem(QString::fromStdString(c.description));
        descItem->setFlags(descItem->flags() & ~Qt::ItemIsEditable);

        m_cvarTable->setItem(i, 0, nameItem);
        m_cvarTable->setItem(i, 1, valItem);
        m_cvarTable->setItem(i, 2, descItem);
    }
    m_isRefreshing = false;
}

void TerrainEnvDock::refreshFromService() {
    if (m_sceneService == nullptr || m_terrainVisibleCheck == nullptr || m_todSlider == nullptr ||
        m_todValueLabel == nullptr || m_fogCheck == nullptr || m_fogEndSpin == nullptr ||
        m_windXSpin == nullptr || m_windZSpin == nullptr) {
        return;
    }
    m_isRefreshing = true;

    m_terrainVisibleCheck->setChecked(m_sceneService->terrain().isVisible());

    const auto& env = m_sceneService->environment();
    m_todSlider->setValue(static_cast<int>(env.timeOfDay * 10.0f));
    m_todValueLabel->setText(QString::number(env.timeOfDay, 'f', 1) + QStringLiteral(" h"));
    m_fogCheck->setChecked(env.fogEnabled);
    m_fogEndSpin->setValue(env.fogEnd);
    m_windXSpin->setValue(env.wind.x);
    m_windZSpin->setValue(env.wind.z);

    populateCVarTable();
    m_isRefreshing = false;
}

void TerrainEnvDock::updateProfilerStats(const engine::SceneStats& stats) {
    if (m_perfFpsLabel == nullptr || m_perfPrimsLabel == nullptr ||
        m_perfEntitiesLabel == nullptr || m_perfAudioLabel == nullptr) {
        return;
    }
    m_perfFpsLabel->setText(QString::number(stats.fps));
    m_perfPrimsLabel->setText(QString::number(stats.primitiveCount));
    m_perfEntitiesLabel->setText(QString::number(stats.entityCount));
    m_perfAudioLabel->setText(QStringLiteral("%1 (%2 active)")
        .arg(QString::fromStdString(stats.activeAudioBackend))
        .arg(stats.activeAudioTriggers));
}

bool TerrainEnvDock::isTerrainSculptActive() const {
    return m_sculptEnableCheck != nullptr && m_terrainVisibleCheck != nullptr &&
           m_sculptEnableCheck->isChecked() && m_terrainVisibleCheck->isChecked();
}

engine::TerrainBrushMode TerrainEnvDock::activeBrushMode() const {
    if (m_brushModeCombo == nullptr) return engine::TerrainBrushMode::Raise;
    const QVariant itemData = m_brushModeCombo->currentData();
    if (!itemData.isValid()) return engine::TerrainBrushMode::Raise;
    return static_cast<engine::TerrainBrushMode>(itemData.toInt());
}

float TerrainEnvDock::brushRadius() const {
    return m_radiusSpin != nullptr ? static_cast<float>(m_radiusSpin->value()) : 7.0f;
}

float TerrainEnvDock::brushStrength() const {
    return m_strengthSpin != nullptr ? static_cast<float>(m_strengthSpin->value()) : 0.35f;
}

void TerrainEnvDock::onTerrainVisibilityToggled(bool checked) {
    if (m_isRefreshing || m_sceneService == nullptr) return;
    m_sceneService->terrain().setVisible(checked);
    emit terrainSculptModeChanged(isTerrainSculptActive());
}

void TerrainEnvDock::onGenerateHillsClicked() {
    if (m_sceneService == nullptr || m_terrainVisibleCheck == nullptr) return;
    m_sceneService->terrain().generateProceduralHills();
    m_sceneService->terrain().setVisible(true);
    m_terrainVisibleCheck->setChecked(true);
}

void TerrainEnvDock::onFlattenTerrainClicked() {
    if (m_sceneService == nullptr || m_terrainVisibleCheck == nullptr) return;
    m_sceneService->terrain().resetFlat(0.0f);
    m_sceneService->terrain().setVisible(true);
    m_terrainVisibleCheck->setChecked(true);
}

void TerrainEnvDock::onEnvironmentUiChanged() {
    if (m_isRefreshing || m_sceneService == nullptr || m_todSlider == nullptr ||
        m_todValueLabel == nullptr || m_fogCheck == nullptr || m_fogEndSpin == nullptr ||
        m_windXSpin == nullptr || m_windZSpin == nullptr) {
        return;
    }
    engine::EnvironmentSettings env = m_sceneService->environment();
    env.timeOfDay = static_cast<float>(m_todSlider->value()) * 0.1f;
    m_todValueLabel->setText(QString::number(env.timeOfDay, 'f', 1) + QStringLiteral(" h"));
    env.fogEnabled = m_fogCheck->isChecked();
    env.fogEnd = static_cast<float>(m_fogEndSpin->value());
    env.wind.x = static_cast<float>(m_windXSpin->value());
    env.wind.z = static_cast<float>(m_windZSpin->value());

    m_sceneService->applyEnvironment(env);
    emit environmentChanged();
}

void TerrainEnvDock::onCVarCellChanged(QTableWidgetItem* item) {
    if (m_isRefreshing || m_cvarTable == nullptr || item == nullptr || item->column() != 1) return;
    auto* nameItem = m_cvarTable->item(item->row(), 0);
    if (nameItem == nullptr) return;
    core::CVarSystem::instance().setFromString(
        nameItem->text().toStdString(),
        item->text().trimmed().toStdString()
    );
}

} // namespace irrcry::editor
