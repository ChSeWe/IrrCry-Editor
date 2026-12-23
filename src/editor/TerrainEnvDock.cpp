#include "editor/TerrainEnvDock.h"
#include "editor/EditorIconCatalog.h"
#include "core/CVarSystem.h"
#include "core/Utf8Path.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QAbstractItemView>
#include <QFileDialog>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSize>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>
#include <exception>
#include <utility>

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

bool TerrainEnvDock::activateToolPage(const QString& pageName) {
    if (!m_tabs) return false;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (m_tabs->tabText(i).compare(pageName, Qt::CaseInsensitive) == 0) {
            m_tabs->setCurrentIndex(i);
            return true;
        }
    }
    return false;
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
    icons::applyButtonIcon(m_genHillsButton, QStringLiteral("heightmap"), QStringLiteral("Generate hills"), 16);
    icons::applyButtonIcon(m_flattenButton, QStringLiteral("terrain"), QStringLiteral("Flatten terrain to zero metres"), 16);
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
    m_tabs->addTab(page, icons::get(QStringLiteral("terrain")), QStringLiteral("Terrain"));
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

    m_fogStartSpin = new QDoubleSpinBox(envGroup);
    m_fogStartSpin->setRange(0.0, 599.0);
    m_fogStartSpin->setValue(35.0);
    connect(m_fogStartSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Fog Start Dist:"), m_fogStartSpin);

    m_fogEndSpin = new QDoubleSpinBox(envGroup);
    m_fogEndSpin->setRange(1.0, 600.0);
    m_fogEndSpin->setValue(140.0);
    connect(m_fogEndSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Fog End Dist:"), m_fogEndSpin);

    m_fogDensitySpin = new QDoubleSpinBox(envGroup);
    m_fogDensitySpin->setRange(0.0, 1.0);
    m_fogDensitySpin->setDecimals(4);
    m_fogDensitySpin->setSingleStep(0.005);
    m_fogDensitySpin->setValue(0.01);
    connect(m_fogDensitySpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Fog Density:"), m_fogDensitySpin);

    m_windXSpin = new QDoubleSpinBox(envGroup);
    m_windXSpin->setRange(-25.0, 25.0);
    m_windXSpin->setValue(1.5);
    connect(m_windXSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Wind X:"), m_windXSpin);

    m_windYSpin = new QDoubleSpinBox(envGroup);
    m_windYSpin->setRange(-25.0, 25.0);
    m_windYSpin->setValue(0.0);
    connect(m_windYSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Wind Y:"), m_windYSpin);

    m_windZSpin = new QDoubleSpinBox(envGroup);
    m_windZSpin->setRange(-25.0, 25.0);
    m_windZSpin->setValue(0.5);
    connect(m_windZSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TerrainEnvDock::onEnvironmentUiChanged);
    form->addRow(QStringLiteral("Wind Z:"), m_windZSpin);

    layout->addWidget(envGroup);

    auto* curveGroup = new QGroupBox(QStringLiteral("24-hour Environment Curve (.env)"), page);
    auto* curveLayout = new QVBoxLayout(curveGroup);
    auto* curveForm = new QFormLayout();
    m_curvePropertyCombo = new QComboBox(curveGroup);
    const std::pair<const char*, engine::EnvironmentProperty> properties[] = {
        {"Fog Start", engine::EnvironmentProperty::FogStart},
        {"Fog End", engine::EnvironmentProperty::FogEnd},
        {"Fog Density", engine::EnvironmentProperty::FogDensity},
        {"Fog Red", engine::EnvironmentProperty::FogRed},
        {"Fog Green", engine::EnvironmentProperty::FogGreen},
        {"Fog Blue", engine::EnvironmentProperty::FogBlue},
        {"Wind X", engine::EnvironmentProperty::WindX},
        {"Wind Y", engine::EnvironmentProperty::WindY},
        {"Wind Z", engine::EnvironmentProperty::WindZ}
    };
    for (const auto& property : properties)
        m_curvePropertyCombo->addItem(QString::fromLatin1(property.first), static_cast<int>(property.second));
    connect(m_curvePropertyCombo, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &TerrainEnvDock::onEnvironmentCurvePropertyChanged);
    m_curveHourSpin = new QDoubleSpinBox(curveGroup);
    m_curveHourSpin->setRange(0.0, 24.0);
    m_curveHourSpin->setDecimals(2);
    m_curveHourSpin->setSuffix(QStringLiteral(" h"));
    m_curveHourSpin->setValue(13.5);
    m_curveValueSpin = new QDoubleSpinBox(curveGroup);
    m_curveValueSpin->setRange(-10000.0, 100000.0);
    m_curveValueSpin->setDecimals(4);
    m_curveInterpolationCombo = new QComboBox(curveGroup);
    m_curveInterpolationCombo->addItem(QStringLiteral("Step"), QStringLiteral("step"));
    m_curveInterpolationCombo->addItem(QStringLiteral("Linear"), QStringLiteral("linear"));
    m_curveInterpolationCombo->addItem(QStringLiteral("Smooth"), QStringLiteral("smooth"));
    m_curveInterpolationCombo->addItem(QStringLiteral("Cubic Hermite"), QStringLiteral("cubic"));
    curveForm->addRow(QStringLiteral("Property:"), m_curvePropertyCombo);
    curveForm->addRow(QStringLiteral("Key Time:"), m_curveHourSpin);
    curveForm->addRow(QStringLiteral("Value:"), m_curveValueSpin);
    curveForm->addRow(QStringLiteral("Interpolation:"), m_curveInterpolationCombo);
    curveLayout->addLayout(curveForm);

    m_environmentCurveTable = new QTableWidget(0, 5, curveGroup);
    m_environmentCurveTable->setHorizontalHeaderLabels({
        QStringLiteral("Hour"), QStringLiteral("Value"), QStringLiteral("Interpolation"),
        QStringLiteral("Tangent In"), QStringLiteral("Tangent Out")});
    m_environmentCurveTable->horizontalHeader()->setStretchLastSection(true);
    m_environmentCurveTable->verticalHeader()->setVisible(false);
    m_environmentCurveTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_environmentCurveTable->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_environmentCurveTable, &QTableWidget::itemChanged,
            this, &TerrainEnvDock::onEnvironmentCurveCellChanged);
    curveLayout->addWidget(m_environmentCurveTable, 1);

    auto* curveButtons = new QHBoxLayout();
    auto* addKey = new QPushButton(QStringLiteral("Add / Replace Key"), curveGroup);
    auto* removeKey = new QPushButton(QStringLiteral("Remove Key"), curveGroup);
    auto* loadPreset = new QPushButton(QStringLiteral("Load .env"), curveGroup);
    auto* savePreset = new QPushButton(QStringLiteral("Save .env"), curveGroup);
    icons::applyButtonIcon(addKey, QStringLiteral("keyframe"), QStringLiteral("Add or replace environment key"), 16);
    icons::applyButtonIcon(removeKey, QStringLiteral("delete"), QStringLiteral("Remove environment key"), 16);
    icons::applyButtonIcon(loadPreset, QStringLiteral("open_folder"), QStringLiteral("Load environment preset"), 16);
    icons::applyButtonIcon(savePreset, QStringLiteral("save"), QStringLiteral("Save environment preset"), 16);
    connect(addKey, &QPushButton::clicked, this, &TerrainEnvDock::onAddEnvironmentKey);
    connect(removeKey, &QPushButton::clicked, this, &TerrainEnvDock::onRemoveEnvironmentKey);
    connect(loadPreset, &QPushButton::clicked, this, &TerrainEnvDock::onLoadEnvironmentPreset);
    connect(savePreset, &QPushButton::clicked, this, &TerrainEnvDock::onSaveEnvironmentPreset);
    curveButtons->addWidget(addKey);
    curveButtons->addWidget(removeKey);
    curveButtons->addStretch(1);
    curveButtons->addWidget(loadPreset);
    curveButtons->addWidget(savePreset);
    curveLayout->addLayout(curveButtons);
    layout->addWidget(curveGroup, 1);
    m_tabs->addTab(page, icons::get(QStringLiteral("sun_light")), QStringLiteral("Environment"));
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
    m_tabs->addTab(page, icons::get(QStringLiteral("profiler_graph")), QStringLiteral("Profiler / CVars"));
    m_tabs->setIconSize(QSize(18, 18));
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
        m_todValueLabel == nullptr || m_fogCheck == nullptr || m_fogStartSpin == nullptr || m_fogEndSpin == nullptr ||
        m_fogDensitySpin == nullptr || m_windXSpin == nullptr || m_windYSpin == nullptr || m_windZSpin == nullptr) {
        return;
    }
    m_isRefreshing = true;

    m_terrainVisibleCheck->setChecked(m_sceneService->terrain().isVisible());

    const auto& env = m_sceneService->environment();
    m_todSlider->setValue(static_cast<int>(env.timeOfDay * 10.0f));
    m_todValueLabel->setText(QString::number(env.timeOfDay, 'f', 1) + QStringLiteral(" h"));
    m_fogCheck->setChecked(env.fogEnabled);
    m_fogStartSpin->setValue(env.fogStart);
    m_fogEndSpin->setValue(env.fogEnd);
    m_fogDensitySpin->setValue(env.fogDensity);
    m_windXSpin->setValue(env.wind.x);
    m_windYSpin->setValue(env.wind.y);
    m_windZSpin->setValue(env.wind.z);
    m_environmentPreset.settings = env;
    if (m_curveHourSpin) m_curveHourSpin->setValue(env.timeOfDay);
    refreshEnvironmentCurveTable();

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

engine::EnvironmentProperty TerrainEnvDock::selectedEnvironmentProperty() const {
    if (!m_curvePropertyCombo) return engine::EnvironmentProperty::FogDensity;
    return static_cast<engine::EnvironmentProperty>(m_curvePropertyCombo->currentData().toInt());
}

void TerrainEnvDock::refreshEnvironmentCurveTable() {
    if (!m_environmentCurveTable || !m_curvePropertyCombo) return;
    const QSignalBlocker blocker(m_environmentCurveTable);
    const auto* curve = m_environmentPreset.findCurve(selectedEnvironmentProperty());
    m_environmentCurveTable->setRowCount(curve ? static_cast<int>(curve->keys.size()) : 0);
    if (!curve) return;
    for (int row = 0; row < static_cast<int>(curve->keys.size()); ++row) {
        const auto& key = curve->keys[static_cast<std::size_t>(row)];
        const QString values[] = {
            QString::number(key.hour, 'f', 2),
            QString::number(key.value, 'g', 8),
            QString::fromLatin1(engine::toString(key.interpolation)),
            QString::number(key.tangentIn, 'g', 8),
            QString::number(key.tangentOut, 'g', 8)
        };
        for (int col = 0; col < 5; ++col)
            m_environmentCurveTable->setItem(row, col, new QTableWidgetItem(values[col]));
    }
}

void TerrainEnvDock::applyPresetAtCurrentTime() {
    if (!m_sceneService || !m_todSlider) return;
    const float hour = static_cast<float>(m_todSlider->value()) * 0.1f;
    m_todValueLabel->setText(QString::number(hour, 'f', 1) + QStringLiteral(" h"));
    m_sceneService->applyEnvironment(m_environmentPreset.evaluate(hour));
    emit environmentChanged();
}

void TerrainEnvDock::onEnvironmentUiChanged() {
    if (m_isRefreshing || m_sceneService == nullptr || m_todSlider == nullptr ||
        m_todValueLabel == nullptr || m_fogCheck == nullptr || m_fogStartSpin == nullptr || m_fogEndSpin == nullptr ||
        m_fogDensitySpin == nullptr || m_windXSpin == nullptr || m_windYSpin == nullptr || m_windZSpin == nullptr) {
        return;
    }
    engine::EnvironmentSettings env = m_environmentPreset.settings;
    env.timeOfDay = static_cast<float>(m_todSlider->value()) * 0.1f;
    env.fogEnabled = m_fogCheck->isChecked();
    env.fogStart = static_cast<float>(m_fogStartSpin->value());
    env.fogEnd = static_cast<float>(m_fogEndSpin->value());
    env.fogDensity = static_cast<float>(m_fogDensitySpin->value());
    env.wind.x = static_cast<float>(m_windXSpin->value());
    env.wind.y = static_cast<float>(m_windYSpin->value());
    env.wind.z = static_cast<float>(m_windZSpin->value());
    m_environmentPreset.settings = env;
    applyPresetAtCurrentTime();
}

void TerrainEnvDock::onAddEnvironmentKey() {
    if (!m_sceneService || !m_curveHourSpin || !m_curveValueSpin || !m_curveInterpolationCombo) return;
    const auto property = selectedEnvironmentProperty();
    const auto current = m_sceneService->environment();
    m_environmentPreset.settings = current;
    engine::EnvironmentInterpolation interpolation{};
    if (!engine::environmentInterpolationFromString(m_curveInterpolationCombo->currentData().toString().toStdString(), interpolation))
        interpolation = engine::EnvironmentInterpolation::Smooth;
    engine::EnvironmentKeyframe key;
    key.hour = static_cast<float>(m_curveHourSpin->value());
    key.value = static_cast<float>(m_curveValueSpin->value());
    key.interpolation = interpolation;
    try {
        if (!m_environmentPreset.ensureCurve(property).upsert(key)) {
            QMessageBox::warning(this, QStringLiteral("Environment Curve"), QStringLiteral("The key contains a non-finite value."));
            return;
        }
    } catch (const std::exception& e) {
        QMessageBox::warning(this, QStringLiteral("Environment Curve"), QString::fromUtf8(e.what()));
        return;
    }
    refreshEnvironmentCurveTable();
    applyPresetAtCurrentTime();
}

void TerrainEnvDock::onRemoveEnvironmentKey() {
    if (!m_environmentCurveTable) return;
    const int row = m_environmentCurveTable->currentRow();
    auto* curve = m_environmentPreset.findCurve(selectedEnvironmentProperty());
    if (!curve || row < 0 || !curve->eraseAt(static_cast<std::size_t>(row))) return;
    refreshEnvironmentCurveTable();
    applyPresetAtCurrentTime();
}

void TerrainEnvDock::onLoadEnvironmentPreset() {
    const QString libraryPath = QStringLiteral("libs/EnvironmentPresets");
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Load Environment Preset"),
        libraryPath, QStringLiteral("Environment Preset (*.env);;JSON Files (*.json);;All Files (*)"));
    if (path.isEmpty()) return;
    engine::EnvironmentPreset loaded;
    std::string error;
    if (!engine::EnvironmentPreset::loadFromFile(core::pathFromUtf8(path.toUtf8().toStdString()), loaded, &error)) {
        QMessageBox::critical(this, QStringLiteral("Environment Preset"), QString::fromStdString(error));
        return;
    }
    m_environmentPreset = std::move(loaded);
    const auto env = m_environmentPreset.settings;
    m_isRefreshing = true;
    m_todSlider->setValue(static_cast<int>(std::lround(env.timeOfDay * 10.0f)));
    m_fogCheck->setChecked(env.fogEnabled);
    m_fogStartSpin->setValue(env.fogStart);
    m_fogEndSpin->setValue(env.fogEnd);
    m_fogDensitySpin->setValue(env.fogDensity);
    m_windXSpin->setValue(env.wind.x);
    m_windYSpin->setValue(env.wind.y);
    m_windZSpin->setValue(env.wind.z);
    m_curveHourSpin->setValue(env.timeOfDay);
    m_isRefreshing = false;
    refreshEnvironmentCurveTable();
    applyPresetAtCurrentTime();
}

void TerrainEnvDock::onSaveEnvironmentPreset() {
    const QString libraryPath = QStringLiteral("libs/EnvironmentPresets/Environment.env");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save Environment Preset"),
        libraryPath, QStringLiteral("Environment Preset (*.env);;JSON Files (*.json)"));
    if (path.isEmpty()) return;
    m_environmentPreset.settings = m_sceneService ? m_sceneService->environment() : m_environmentPreset.settings;
    std::string error;
    if (!engine::EnvironmentPreset::saveToFile(core::pathFromUtf8(path.toUtf8().toStdString()), m_environmentPreset, &error)) {
        QMessageBox::critical(this, QStringLiteral("Environment Preset"), QString::fromStdString(error));
        return;
    }
    if (statusTip().isEmpty()) setStatusTip(QStringLiteral("Environment preset saved"));
}

void TerrainEnvDock::onEnvironmentCurveCellChanged(QTableWidgetItem* item) {
    if (m_isRefreshing || !item || item->row() < 0 || item->row() >= m_environmentCurveTable->rowCount()) return;
    auto* curve = m_environmentPreset.findCurve(selectedEnvironmentProperty());
    if (!curve || static_cast<std::size_t>(item->row()) >= curve->keys.size()) return;
    auto key = curve->keys[static_cast<std::size_t>(item->row())];
    auto parse = [](QTableWidget* table, int row, int column, float& value) {
        bool ok = false;
        const float candidate = table->item(row, column)->text().toFloat(&ok);
        if (!ok || !std::isfinite(candidate)) return false;
        value = candidate;
        return true;
    };
    if (!parse(m_environmentCurveTable, item->row(), 0, key.hour) ||
        !parse(m_environmentCurveTable, item->row(), 1, key.value) ||
        !parse(m_environmentCurveTable, item->row(), 3, key.tangentIn) ||
        !parse(m_environmentCurveTable, item->row(), 4, key.tangentOut)) {
        refreshEnvironmentCurveTable();
        return;
    }
    if (!engine::environmentInterpolationFromString(
            m_environmentCurveTable->item(item->row(), 2)->text().toStdString(), key.interpolation)) {
        refreshEnvironmentCurveTable();
        return;
    }
    curve->keys.erase(curve->keys.begin() + item->row());
    if (!curve->upsert(key)) {
        refreshEnvironmentCurveTable();
        return;
    }
    refreshEnvironmentCurveTable();
    applyPresetAtCurrentTime();
}

void TerrainEnvDock::onEnvironmentCurvePropertyChanged() {
    if (m_curveValueSpin && m_sceneService)
        m_curveValueSpin->setValue(engine::environmentValue(m_sceneService->environment(), selectedEnvironmentProperty()));
    refreshEnvironmentCurveTable();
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
