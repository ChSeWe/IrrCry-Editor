#pragma once

#include "engine/IrrlichtSceneService.h"

#include <QTimer>
#include <QWidget>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QTabWidget;

namespace irrcry::editor {

/**
 * @brief Unity Workflow Suite Dock:
 *        - Unity Package Manager (UPM / Git URLs / Scoped Registries / Addressables / .asmdef)
 *        - ScriptableObject Data Assets & Prefab Variants
 *        - Animator Controller State Machine Debugger & Coroutine Scheduler
 *        - Enter Play Mode Fast-Toggle (No Domain/Scene Reload) & Cross-Platform Build Targets
 */
class UnityToolsDock final : public QWidget {
    Q_OBJECT

public:
    explicit UnityToolsDock(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);
    ~UnityToolsDock() override;

    void refreshAll();
    bool activateToolPage(const QString& pageName);
    bool focusTool(const QString& toolId);

private slots:
    void onAddGitPackageClicked();
    void onPackageItemClicked();
    void onSoSelectionChanged(int index);
    void onAddVariantClicked();
    void onAnimatorParamChanged();
    void onAnimatorTriggerClicked();
    void onStartCoroutineClicked();

private:
    engine::IrrlichtSceneService* m_sceneService{nullptr};
    QTabWidget* m_tabs{nullptr};

    QListWidget*    m_pkgList{nullptr};
    QLineEdit*      m_gitIdEdit{nullptr};
    QLineEdit*      m_gitUrlEdit{nullptr};

    QComboBox*      m_soCombo{nullptr};
    QListWidget*    m_soFieldsList{nullptr};
    QListWidget*    m_variantsList{nullptr};
    QLineEdit*      m_variantNameEdit{nullptr};

    QLabel*         m_animStateLabel{nullptr};
    QDoubleSpinBox* m_animSpeedSpin{nullptr};
    QDoubleSpinBox* m_animGroundSpin{nullptr};
    QLabel*         m_coroutineStatusLabel{nullptr};

    QCheckBox*      m_noDomainReloadCheck{nullptr};
    QCheckBox*      m_noSceneReloadCheck{nullptr};
    QComboBox*      m_buildTargetCombo{nullptr};

    QTimer          m_refreshTimer;
};

} // namespace irrcry::editor
