#pragma once

#include "core/ComponentSystem.h"
#include "core/Types.h"
#include "editor/UndoCommands.h"
#include "engine/IrrlichtSceneService.h"

#include <QWidget>

#include <array>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QUndoStack;

namespace irrcry::editor {

/**
 * @brief CRYENGINE 3.5.8 / 5.7.1 RollupBar + Property Inspector with Components,
 *        PBR Material Editor, CryDesigner/Objects creation, Layers, and QUndoStack.
 */
class InspectorDock final : public QWidget {
    Q_OBJECT

public:
    explicit InspectorDock(
        engine::IrrlichtSceneService* sceneService,
        QUndoStack* undoStack,
        QWidget* parent = nullptr
    );

    void setSelectedEntity(core::EntityId entityId);
    void refreshFromService();
    void refreshLayersTab();
    void setActiveLayerForCreation(core::LayerId layerId) noexcept { m_creationLayerId = layerId; }
    /** Rev. 10 journaling: editor mutations forward serialized deltas to the project store. */
    void setProjectDeltaSink(ProjectDeltaCallback sink) { m_projectDeltaSink = std::move(sink); }

signals:
    void entityMutated(irrcry::core::EntityId entityId);
    void sceneStructureChanged();
    void entitySelected(irrcry::core::EntityId entityId);
    void materialChanged(irrcry::core::EntityId entityId);

private slots:
    void onNameEditingFinished();
    void onVisibleToggled(bool checked);
    void onLayerComboChanged(int index);
    void onTransformSpinChanged();
    void onDeleteClicked();
    void onLayerTableItemChanged(QTreeWidgetItem* item, int column);

    // Components tab
    void onAddComponentClicked();
    void onRemoveComponentClicked();
    void onComponentParamChanged();

    // Material tab
    void onMaterialParamChanged();
    void onBrowseTextureClicked();

private:
    void buildPropertiesTab();
    void buildComponentsTab();
    void buildMaterialTab();
    void buildObjectsTab();
    void buildLayersTab();
    void refreshComponentsTab();
    void refreshMaterialTab(const std::optional<engine::SceneEntityRecord>& record);
    void spawnPrimitive(engine::EntityKind kind);

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    QUndoStack* m_undoStack{nullptr};
    ProjectDeltaCallback m_projectDeltaSink;

    core::EntityId m_selectedEntity;
    core::LayerId  m_creationLayerId;
    bool m_isRefreshing{false};

    QTabWidget* m_tabs{nullptr};

    // Properties Tab
    QWidget*     m_propsContent{nullptr};
    QLabel*      m_emptyHintLabel{nullptr};
    QLineEdit*   m_nameEdit{nullptr};
    QLabel*      m_idLabel{nullptr};
    QLabel*      m_kindLabel{nullptr};
    QComboBox*   m_layerCombo{nullptr};
    QCheckBox*   m_visibleCheck{nullptr};
    QPushButton* m_deleteButton{nullptr};

    std::array<QDoubleSpinBox*, 3> m_posSpins{};
    std::array<QDoubleSpinBox*, 3> m_rotSpins{};
    std::array<QDoubleSpinBox*, 3> m_scaleSpins{};

    // Components Tab
    QComboBox*      m_addCompCombo{nullptr};
    QPushButton*    m_addCompBtn{nullptr};
    QPushButton*    m_remCompBtn{nullptr};
    QListWidget*    m_compList{nullptr};
    QCheckBox*      m_compEnabledCheck{nullptr};
    QDoubleSpinBox* m_rbMassSpin{nullptr};
    QCheckBox*      m_rbStaticCheck{nullptr};
    QCheckBox*      m_rbGravityCheck{nullptr};
    QLineEdit*      m_trigEventEdit{nullptr};
    QLineEdit*      m_audioTriggerEdit{nullptr};
    QDoubleSpinBox* m_aiSpeedSpin{nullptr};
    QDoubleSpinBox* m_aiTargetXSpin{nullptr};
    QDoubleSpinBox* m_aiTargetZSpin{nullptr};
    QDoubleSpinBox* m_clothSensSpin{nullptr};

    // Material (PBR) Tab
    QSpinBox*       m_diffR{nullptr};
    QSpinBox*       m_diffG{nullptr};
    QSpinBox*       m_diffB{nullptr};
    QSpinBox*       m_diffA{nullptr};
    QSpinBox*       m_ambientR{nullptr};
    QSpinBox*       m_ambientG{nullptr};
    QSpinBox*       m_ambientB{nullptr};
    QSpinBox*       m_specularR{nullptr};
    QSpinBox*       m_specularG{nullptr};
    QSpinBox*       m_specularB{nullptr};
    QSpinBox*       m_emissiveR{nullptr};
    QSpinBox*       m_emissiveG{nullptr};
    QSpinBox*       m_emissiveB{nullptr};
    QDoubleSpinBox* m_shininessSpin{nullptr};
    QCheckBox*      m_matWireCheck{nullptr};
    QCheckBox*      m_matLightCheck{nullptr};
    QCheckBox*      m_matCullCheck{nullptr};
    QCheckBox*      m_matTransCheck{nullptr};
    QLineEdit*      m_matTextureEdit{nullptr};
    QLineEdit*      m_matTexture2Edit{nullptr};
    QLineEdit*      m_matTexture3Edit{nullptr};
    QLineEdit*      m_matTexture4Edit{nullptr};

    // Layers Tab
    QTreeWidget* m_layersTree{nullptr};
};

} // namespace irrcry::editor
