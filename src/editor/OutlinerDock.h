#pragma once

#include "core/Types.h"
#include "editor/UndoCommands.h"
#include "engine/IrrlichtSceneService.h"

#include <QWidget>

class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class QUndoStack;

namespace irrcry::editor {

/**
 * @brief Layer-based Scene Outliner synchronized with IrrlichtSceneService and QUndoStack.
 */
class OutlinerDock final : public QWidget {
    Q_OBJECT

public:
    explicit OutlinerDock(
        engine::IrrlichtSceneService* sceneService,
        QUndoStack* undoStack,
        QWidget* parent = nullptr
    );

    void rebuildTree();
    void setSelectedEntity(core::EntityId entityId);
    [[nodiscard]] core::EntityId selectedEntity() const noexcept { return m_selectedEntity; }
    [[nodiscard]] std::vector<core::EntityId> selectedEntities() const;
    void selectAllEntities();
    void selectNoEntities();
    void invertEntitySelection();
    [[nodiscard]] core::LayerId activeLayer() const noexcept { return m_activeLayer; }
    /** Rev. 10 journaling: editor mutations forward serialized deltas to the project store. */
    void setProjectDeltaSink(ProjectDeltaCallback sink) { m_projectDeltaSink = std::move(sink); }

signals:
    void entitySelected(irrcry::core::EntityId entityId);
    void focusEntityRequested(irrcry::core::EntityId entityId);
    void sceneStructureChanged();
    void entityMutated(irrcry::core::EntityId entityId);

private slots:
    void onFilterTextChanged(const QString& text);
    void onItemSelectionChanged();
    void onItemChanged(QTreeWidgetItem* item, int column);
    void onContextMenuRequested(const QPoint& pos);
    void onAddLayerClicked();

private:
    void applyFilter();
    void spawnEntityViaUndo(engine::EntityKind kind, core::LayerId targetLayer);
    void deleteEntityViaUndo(core::EntityId entityId);
    void deleteEntitiesViaUndo(std::vector<core::EntityId> entityIds);

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    QUndoStack* m_undoStack{nullptr};
    ProjectDeltaCallback m_projectDeltaSink;

    QLineEdit*   m_filterEdit{nullptr};
    QPushButton* m_addLayerButton{nullptr};
    QTreeWidget* m_tree{nullptr};

    core::EntityId m_selectedEntity;
    std::vector<core::EntityId> m_selectedEntities;
    core::LayerId  m_activeLayer;
    bool m_isRebuilding{false};
};

} // namespace irrcry::editor
