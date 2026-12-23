#pragma once

#include "engine/IrrlichtSceneService.h"
#include "engine/EnvironmentPreset.h"
#include "engine/TerrainService.h"

#include <QWidget>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTabWidget;
class QTableWidget;
class QTableWidgetItem;

namespace irrcry::editor {

/**
 * @brief CRYENGINE Terrain Sculpting, Environment (Time of Day / Fog / Wind),
 *        and Live Profiler + CVar Management Dock.
 */
class TerrainEnvDock final : public QWidget {
    Q_OBJECT

public:
    explicit TerrainEnvDock(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);

    void refreshFromService();
    bool activateToolPage(const QString& pageName);
    void updateProfilerStats(const engine::SceneStats& stats);

    [[nodiscard]] bool isTerrainSculptActive() const;
    [[nodiscard]] engine::TerrainBrushMode activeBrushMode() const;
    [[nodiscard]] float brushRadius() const;
    [[nodiscard]] float brushStrength() const;

signals:
    void terrainSculptModeChanged(bool active);
    void environmentChanged();

private slots:
    void onTerrainVisibilityToggled(bool checked);
    void onGenerateHillsClicked();
    void onFlattenTerrainClicked();
    void onEnvironmentUiChanged();
    void onAddEnvironmentKey();
    void onRemoveEnvironmentKey();
    void onLoadEnvironmentPreset();
    void onSaveEnvironmentPreset();
    void onEnvironmentCurveCellChanged(QTableWidgetItem* item);
    void onEnvironmentCurvePropertyChanged();
    void onCVarCellChanged(QTableWidgetItem* item);

private:
    void buildTerrainTab();
    void buildEnvironmentTab();
    void buildProfilerCVarTab();
    void populateCVarTable();
    void refreshEnvironmentCurveTable();
    void applyPresetAtCurrentTime();
    [[nodiscard]] engine::EnvironmentProperty selectedEnvironmentProperty() const;

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    bool m_isRefreshing{false};

    QTabWidget* m_tabs{nullptr};

    // Terrain
    QCheckBox*      m_terrainVisibleCheck{nullptr};
    QCheckBox*      m_sculptEnableCheck{nullptr};
    QComboBox*      m_brushModeCombo{nullptr};
    QDoubleSpinBox* m_radiusSpin{nullptr};
    QDoubleSpinBox* m_strengthSpin{nullptr};
    QPushButton*    m_genHillsButton{nullptr};
    QPushButton*    m_flattenButton{nullptr};

    // Environment
    QSlider*        m_todSlider{nullptr};
    QLabel*         m_todValueLabel{nullptr};
    QCheckBox*      m_fogCheck{nullptr};
    QDoubleSpinBox* m_fogStartSpin{nullptr};
    QDoubleSpinBox* m_fogEndSpin{nullptr};
    QDoubleSpinBox* m_fogDensitySpin{nullptr};
    QDoubleSpinBox* m_windXSpin{nullptr};
    QDoubleSpinBox* m_windYSpin{nullptr};
    QDoubleSpinBox* m_windZSpin{nullptr};
    engine::EnvironmentPreset m_environmentPreset;
    QComboBox* m_curvePropertyCombo{nullptr};
    QDoubleSpinBox* m_curveHourSpin{nullptr};
    QDoubleSpinBox* m_curveValueSpin{nullptr};
    QComboBox* m_curveInterpolationCombo{nullptr};
    QTableWidget* m_environmentCurveTable{nullptr};

    // Profiler + CVars
    QLabel*       m_perfFpsLabel{nullptr};
    QLabel*       m_perfPrimsLabel{nullptr};
    QLabel*       m_perfEntitiesLabel{nullptr};
    QLabel*       m_perfAudioLabel{nullptr};
    QTableWidget* m_cvarTable{nullptr};
};

} // namespace irrcry::editor
