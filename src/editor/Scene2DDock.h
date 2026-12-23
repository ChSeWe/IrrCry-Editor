#pragma once

#include "core/Types.h"
#include "editor/Viewport2DWidget.h"
#include "engine/IrrlichtSceneService.h"

#include <QTimer>
#include <QWidget>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace irrcry::editor {

/**
 * @brief Godot-style 2D Scene Tree + Inspector + @export generator +
 *        TileMap Auto-Tile Brush Palette + Live Remote Scene Editing toggle.
 */
class Scene2DDock final : public QWidget {
    Q_OBJECT

public:
    explicit Scene2DDock(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);
    ~Scene2DDock() override;

    void rebuildTree();
    void setSelectedNode2D(core::Node2DId id);
    void refreshInspector();
    bool setActiveTool(Viewport2DTool tool);
    /** Receives the Asset Browser selection; useSelectedAsset() applies compatible resources. */
    void setSelectedAsset(const QString& filePath, const QString& assetTag, const QString& projectRoot);

signals:
    void node2DSelected(irrcry::core::Node2DId id);
    void toolChanged(irrcry::editor::Viewport2DTool tool);
    void scene2DMutated();

private slots:
    void onAddNodeClicked();
    void onDeleteNodeClicked();
    void onReparentRootClicked();
    void onSaveTscnClicked();
    void onInstanceTscnClicked();
    void onAssignSelectedAssetClicked();
    void onTreeSelectionChanged();
    void onTreeItemChanged(QTreeWidgetItem* item, int column);
    void onInspectorEdited();
    void onToolComboChanged(int index);

private:
    void rebuildExportFieldsUI(const engine::Node2DRecord& rec);

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    core::Node2DId m_selectedId;
    bool m_rebuilding{false};
    bool m_refreshing{false};

    QComboBox*      m_toolCombo{nullptr};
    QComboBox*      m_addKindCombo{nullptr};
    QCheckBox*      m_liveRemoteCheck{nullptr};
    QCheckBox*      m_pixelPerfectCheck{nullptr};
    QCheckBox*      m_editorTickCheck{nullptr};
    QTreeWidget*    m_tree{nullptr};
    QLabel*         m_selectedAssetLabel{nullptr};
    QString         m_selectedAssetPath;
    QString         m_selectedAssetTag;
    QString         m_projectRoot;

    QLineEdit*      m_nameEdit{nullptr};
    QLabel*         m_idKindLabel{nullptr};
    QDoubleSpinBox* m_posXSpin{nullptr};
    QDoubleSpinBox* m_posYSpin{nullptr};
    QDoubleSpinBox* m_rotSpin{nullptr};
    QDoubleSpinBox* m_scaleXSpin{nullptr};
    QDoubleSpinBox* m_scaleYSpin{nullptr};
    QSpinBox*       m_zIndexSpin{nullptr};
    QComboBox*      m_sortingLayerCombo{nullptr};
    QSpinBox*       m_orderInLayerSpin{nullptr};
    QComboBox*      m_sortPointCombo{nullptr};
    QComboBox*      m_transparencySortCombo{nullptr};
    QCheckBox*      m_ySortCheck{nullptr};
    QCheckBox*      m_nineSliceCheck{nullptr};
    QLineEdit*      m_animClipEdit{nullptr};
    QCheckBox*      m_areaLocalGCheck{nullptr};
    QDoubleSpinBox* m_areaLocalGSpin{nullptr};
    QDoubleSpinBox* m_lightRadiusSpin{nullptr};
    QDoubleSpinBox* m_shaderTintSpin{nullptr};
    QCheckBox*      m_camPixelPerfectCheck{nullptr};
    QLineEdit*      m_uiSampleEdit{nullptr};

    QWidget*        m_exportContainer{nullptr};
    QVBoxLayout*    m_exportLayout{nullptr};

    QTimer          m_remoteSyncTimer;
    QTimer          m_editorTickTimer;
};

} // namespace irrcry::editor
