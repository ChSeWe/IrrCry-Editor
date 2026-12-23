#include "editor/Scene2DDock.h"
#include "core/CVarSystem.h"
#include "core/Logger.h"
#include "core/Script2DVM.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <unordered_map>

namespace irrcry::editor {

Scene2DDock::Scene2DDock(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(6, 6, 6, 6);
    rootLayout->setSpacing(6);

    // 1. TileMap & 2D Tool Selector + Live Remote Scene Edit toggle
    auto* toolRow = new QHBoxLayout();
    m_toolCombo = new QComboBox(this);
    m_toolCombo->addItem(QStringLiteral("Select / Drag Node2D"), static_cast<int>(Viewport2DTool::SelectAndDrag));
    m_toolCombo->addItem(QStringLiteral("Paint Tile: Grass (Auto-Tile)"), static_cast<int>(Viewport2DTool::PaintGrassAutoTile));
    m_toolCombo->addItem(QStringLiteral("Paint Tile: One-Way Platform"), static_cast<int>(Viewport2DTool::PaintOneWayPlatform));
    m_toolCombo->addItem(QStringLiteral("Paint Tile: Solid Stone"), static_cast<int>(Viewport2DTool::PaintSolidStone));
    m_toolCombo->addItem(QStringLiteral("Paint Tile: Hazard Lava"), static_cast<int>(Viewport2DTool::PaintHazardLava));
    m_toolCombo->addItem(QStringLiteral("Erase Tile (Empty)"), static_cast<int>(Viewport2DTool::EraseTile));
    m_toolCombo->addItem(QStringLiteral("Test NavServer2D A* Path"), static_cast<int>(Viewport2DTool::TestNavPath));
    connect(m_toolCombo, &QComboBox::currentIndexChanged, this, &Scene2DDock::onToolComboChanged);

    m_pixelPerfectCheck = new QCheckBox(QStringLiteral("PixelSnap"), this);
    m_pixelPerfectCheck->setChecked(core::CVarSystem::instance().getBool("r_2dPixelPerfect", false));
    m_editorTickCheck = new QCheckBox(QStringLiteral("Editor Tick: Sprite Preview"), this);
    m_editorTickCheck->setToolTip(QStringLiteral("Advances AnimatedSprite previews without running gameplay physics/scripts."));
    connect(m_pixelPerfectCheck, &QCheckBox::toggled, this, [this](bool on) {
        core::CVarSystem::instance().setBool("r_2dPixelPerfect", on);
        emit scene2DMutated();
    });

    toolRow->addWidget(m_toolCombo, 1);
    toolRow->addWidget(m_pixelPerfectCheck);
    toolRow->addWidget(m_editorTickCheck);
    rootLayout->addLayout(toolRow);

    // 2. Node Creation & .tscn Nested Scene Controls
    auto* addRow = new QHBoxLayout();
    m_addKindCombo = new QComboBox(this);
    const engine::Node2DKind kinds[] = {
        engine::Node2DKind::Node2D,
        engine::Node2DKind::Sprite2D,
        engine::Node2DKind::AnimatedSprite2D,
        engine::Node2DKind::CharacterBody2D,
        engine::Node2DKind::Area2D,
        engine::Node2DKind::Polygon2D,
        engine::Node2DKind::Line2D,
        engine::Node2DKind::PointLight2D,
        engine::Node2DKind::LightOccluder2D,
        engine::Node2DKind::Parallax2D,
        engine::Node2DKind::CanvasGroup,
        engine::Node2DKind::RemoteTransform2D,
        engine::Node2DKind::Camera2D,
        engine::Node2DKind::NavigationRegion2D,
        engine::Node2DKind::NavigationObstacle2D,
        engine::Node2DKind::UIControlContainer,
        engine::Node2DKind::VFX2DEmitter
    };
    for (engine::Node2DKind k : kinds) {
        m_addKindCombo->addItem(QString::fromStdString(engine::toString(k)), static_cast<int>(k));
    }
    auto* addBtn = new QPushButton(QStringLiteral("+ Node2D"), this);
    auto* delBtn = new QPushButton(QStringLiteral("Del"), this);
    connect(addBtn, &QPushButton::clicked, this, &Scene2DDock::onAddNodeClicked);
    connect(delBtn, &QPushButton::clicked, this, &Scene2DDock::onDeleteNodeClicked);

    addRow->addWidget(m_addKindCombo, 1);
    addRow->addWidget(addBtn);
    addRow->addWidget(delBtn);
    rootLayout->addLayout(addRow);

    auto* tscnRow = new QHBoxLayout();
    auto* saveTscnBtn = new QPushButton(QStringLiteral("Save .tscn"), this);
    auto* instTscnBtn = new QPushButton(QStringLiteral("Instance .tscn"), this);
    auto* rootBtn = new QPushButton(QStringLiteral("To Root"), this);
    m_liveRemoteCheck = new QCheckBox(QStringLiteral("Live Remote"), this);
    m_liveRemoteCheck->setChecked(true);
    connect(saveTscnBtn, &QPushButton::clicked, this, &Scene2DDock::onSaveTscnClicked);
    connect(instTscnBtn, &QPushButton::clicked, this, &Scene2DDock::onInstanceTscnClicked);
    connect(rootBtn, &QPushButton::clicked, this, &Scene2DDock::onReparentRootClicked);
    tscnRow->addWidget(saveTscnBtn);
    tscnRow->addWidget(instTscnBtn);
    tscnRow->addWidget(rootBtn);
    tscnRow->addWidget(m_liveRemoteCheck);
    rootLayout->addLayout(tscnRow);

    auto* assetRow = new QHBoxLayout();
    m_selectedAssetLabel = new QLabel(QStringLiteral("No asset selected in Asset Browser"), this);
    m_selectedAssetLabel->setObjectName(QStringLiteral("MutedHintLabel"));
    m_selectedAssetLabel->setWordWrap(true);
    auto* assignAssetButton = new QPushButton(QStringLiteral("Assign to Selected Node"), this);
    assignAssetButton->setToolTip(QStringLiteral("Assign a selected texture or SpriteFrames resource to the active 2D sprite node."));
    connect(assignAssetButton, &QPushButton::clicked, this, &Scene2DDock::onAssignSelectedAssetClicked);
    assetRow->addWidget(m_selectedAssetLabel, 1);
    assetRow->addWidget(assignAssetButton);
    rootLayout->addLayout(assetRow);

    // 3. Godot Node2D Hierarchy Tree
    m_tree = new QTreeWidget(this);
    m_tree->setHeaderLabels({QStringLiteral("Node2D Scene Tree"), QStringLiteral("Type")});
    m_tree->setMaximumHeight(210);
    m_tree->setAlternatingRowColors(true);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &Scene2DDock::onTreeSelectionChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &Scene2DDock::onTreeItemChanged);
    rootLayout->addWidget(m_tree);

    // 4. Scrollable Node2D Inspector + @export Vars
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* inspWidget = new QWidget(scroll);
    auto* inspLayout = new QVBoxLayout(inspWidget);
    inspLayout->setContentsMargins(2, 2, 2, 2);

    auto* formGroup = new QGroupBox(QStringLiteral("Node2D Properties"), inspWidget);
    auto* form = new QFormLayout(formGroup);

    m_nameEdit = new QLineEdit(formGroup);
    m_idKindLabel = new QLabel(QStringLiteral("--"), formGroup);
    m_posXSpin = new QDoubleSpinBox(formGroup);
    m_posYSpin = new QDoubleSpinBox(formGroup);
    m_rotSpin = new QDoubleSpinBox(formGroup);
    m_scaleXSpin = new QDoubleSpinBox(formGroup);
    m_scaleYSpin = new QDoubleSpinBox(formGroup);
    m_zIndexSpin = new QSpinBox(formGroup);
    m_sortingLayerCombo = new QComboBox(formGroup);
    m_orderInLayerSpin = new QSpinBox(formGroup);
    m_sortPointCombo = new QComboBox(formGroup);
    m_transparencySortCombo = new QComboBox(formGroup);
    if (m_sceneService != nullptr) {
        for (const auto& layer : m_sceneService->scene2D().sortingLayers()) {
            m_sortingLayerCombo->addItem(QString::fromStdString(layer.name));
        }
    }
    m_sortPointCombo->addItem(QStringLiteral("Center"), static_cast<int>(engine::SpriteSortPoint::Center));
    m_sortPointCombo->addItem(QStringLiteral("Pivot"), static_cast<int>(engine::SpriteSortPoint::Pivot));
    m_transparencySortCombo->addItem(QStringLiteral("Orthographic"), static_cast<int>(engine::TransparencySortMode::Orthographic));
    m_transparencySortCombo->addItem(QStringLiteral("Perspective"), static_cast<int>(engine::TransparencySortMode::Perspective));
    m_transparencySortCombo->addItem(QStringLiteral("Custom Axis"), static_cast<int>(engine::TransparencySortMode::CustomAxis));
    m_ySortCheck = new QCheckBox(QStringLiteral("Y-Sort Children"), formGroup);
    m_nineSliceCheck = new QCheckBox(QStringLiteral("9-Slice Sprite"), formGroup);
    m_animClipEdit = new QLineEdit(formGroup);
    m_areaLocalGCheck = new QCheckBox(QStringLiteral("Area2D Gravity Override"), formGroup);
    m_areaLocalGSpin = new QDoubleSpinBox(formGroup);
    m_lightRadiusSpin = new QDoubleSpinBox(formGroup);
    m_shaderTintSpin = new QDoubleSpinBox(formGroup);
    m_camPixelPerfectCheck = new QCheckBox(QStringLiteral("Pixel-Perfect Camera2D"), formGroup);
    m_uiSampleEdit = new QLineEdit(formGroup);

    for (auto* sp : {m_posXSpin, m_posYSpin}) {
        sp->setRange(-10000.0, 10000.0);
        sp->setSuffix(QStringLiteral(" px"));
    }
    m_rotSpin->setRange(-360.0, 360.0);
    m_rotSpin->setSuffix(QStringLiteral(" deg"));
    for (auto* sp : {m_scaleXSpin, m_scaleYSpin}) {
        sp->setRange(0.1, 20.0);
        sp->setSingleStep(0.1);
    }
    m_zIndexSpin->setRange(-1000, 1000);
    m_orderInLayerSpin->setRange(-100000, 100000);
    m_areaLocalGSpin->setRange(-2000.0, 2000.0);
    m_lightRadiusSpin->setRange(16.0, 2000.0);
    m_shaderTintSpin->setRange(0.0, 1.0);
    m_shaderTintSpin->setSingleStep(0.05);

    form->addRow(QStringLiteral("Name:"), m_nameEdit);
    form->addRow(QStringLiteral("ID / Kind:"), m_idKindLabel);
    form->addRow(QStringLiteral("Pos X (px):"), m_posXSpin);
    form->addRow(QStringLiteral("Pos Y (px):"), m_posYSpin);
    form->addRow(QStringLiteral("Rotation:"), m_rotSpin);
    form->addRow(QStringLiteral("Scale X:"), m_scaleXSpin);
    form->addRow(QStringLiteral("Scale Y:"), m_scaleYSpin);
    form->addRow(QStringLiteral("Z-Index:"), m_zIndexSpin);
    form->addRow(QStringLiteral("Sorting Layer:"), m_sortingLayerCombo);
    form->addRow(QStringLiteral("Order in Layer:"), m_orderInLayerSpin);
    form->addRow(QStringLiteral("Sprite Sort Point:"), m_sortPointCombo);
    form->addRow(QStringLiteral("Transparency Sort:"), m_transparencySortCombo);
    form->addRow(m_ySortCheck);
    form->addRow(m_nineSliceCheck);
    form->addRow(QStringLiteral("Anim Clip:"), m_animClipEdit);
    form->addRow(m_areaLocalGCheck);
    form->addRow(QStringLiteral("Area Gravity:"), m_areaLocalGSpin);
    form->addRow(QStringLiteral("Light Radius:"), m_lightRadiusSpin);
    form->addRow(QStringLiteral("Shader Tint:"), m_shaderTintSpin);
    form->addRow(m_camPixelPerfectCheck);
    form->addRow(QStringLiteral("UI HUD Text:"), m_uiSampleEdit);

    inspLayout->addWidget(formGroup);

    auto* exportGroup = new QGroupBox(QStringLiteral("@export Script Variables"), inspWidget);
    m_exportLayout = new QVBoxLayout(exportGroup);
    m_exportContainer = exportGroup;
    inspLayout->addWidget(exportGroup);
    inspLayout->addStretch(1);

    scroll->setWidget(inspWidget);
    rootLayout->addWidget(scroll, 1);

    // Connect Inspector edit signals
    connect(m_nameEdit, &QLineEdit::editingFinished, this, &Scene2DDock::onInspectorEdited);
    connect(m_animClipEdit, &QLineEdit::editingFinished, this, &Scene2DDock::onInspectorEdited);
    connect(m_uiSampleEdit, &QLineEdit::editingFinished, this, &Scene2DDock::onInspectorEdited);
    for (auto* sp : {m_posXSpin, m_posYSpin, m_rotSpin, m_scaleXSpin, m_scaleYSpin, m_areaLocalGSpin, m_lightRadiusSpin, m_shaderTintSpin}) {
        connect(sp, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &Scene2DDock::onInspectorEdited);
    }
    connect(m_zIndexSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &Scene2DDock::onInspectorEdited);
    connect(m_orderInLayerSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &Scene2DDock::onInspectorEdited);
    connect(m_sortingLayerCombo, &QComboBox::currentIndexChanged, this, &Scene2DDock::onInspectorEdited);
    connect(m_sortPointCombo, &QComboBox::currentIndexChanged, this, &Scene2DDock::onInspectorEdited);
    connect(m_transparencySortCombo, &QComboBox::currentIndexChanged, this, &Scene2DDock::onInspectorEdited);
    for (auto* cb : {m_ySortCheck, m_nineSliceCheck, m_areaLocalGCheck, m_camPixelPerfectCheck}) {
        connect(cb, &QCheckBox::toggled, this, &Scene2DDock::onInspectorEdited);
    }

    // Live Remote Scene Editing sync timer during Play Mode
    connect(&m_remoteSyncTimer, &QTimer::timeout, this, [this]() {
        if (m_liveRemoteCheck != nullptr && m_liveRemoteCheck->isChecked() && m_selectedId.isValid()) {
            refreshInspector();
        }
    });
    m_remoteSyncTimer.start(250);

    m_editorTickTimer.setInterval(16);
    connect(m_editorTickCheck, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled) m_editorTickTimer.start();
        else m_editorTickTimer.stop();
    });
    connect(&m_editorTickTimer, &QTimer::timeout, this, [this]() {
        if (m_sceneService == nullptr || m_editorTickCheck == nullptr || !m_editorTickCheck->isChecked()) return;
        m_sceneService->scene2D().advanceSpriteAnimations(1.0f / 60.0f);
        emit scene2DMutated();
    });

    rebuildTree();
}

Scene2DDock::~Scene2DDock() {
    m_remoteSyncTimer.stop();
    m_editorTickTimer.stop();
}

void Scene2DDock::rebuildTree() {
    if (m_sceneService == nullptr || m_tree == nullptr) return;
    m_rebuilding = true;
    m_tree->clear();

    const auto nodes = m_sceneService->scene2D().allNodes();
    std::unordered_map<std::uint64_t, QTreeWidgetItem*> itemMap;

    for (const auto& rec : nodes) {
        auto* item = new QTreeWidgetItem();
        item->setText(0, QString::fromStdString(rec.name));
        item->setText(1, QString::fromStdString(engine::toString(rec.kind)));
        item->setData(0, Qt::UserRole, QVariant::fromValue(static_cast<qulonglong>(rec.id.value)));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, rec.visible ? Qt::Checked : Qt::Unchecked);
        itemMap[rec.id.value] = item;
    }

    for (const auto& rec : nodes) {
        QTreeWidgetItem* item = itemMap[rec.id.value];
        if (item == nullptr) continue;
        if (rec.parentId.isValid() && rec.parentId != rec.id && itemMap.contains(rec.parentId.value)) {
            itemMap[rec.parentId.value]->addChild(item);
        } else {
            m_tree->addTopLevelItem(item);
        }
        if (rec.id == m_selectedId) {
            item->setSelected(true);
        }
    }

    m_tree->expandAll();
    m_rebuilding = false;
}

void Scene2DDock::setSelectedNode2D(core::Node2DId id) {
    m_selectedId = id;
    rebuildTree();
    refreshInspector();
}

void Scene2DDock::refreshInspector() {
    if (m_sceneService == nullptr || m_idKindLabel == nullptr || m_nameEdit == nullptr ||
        m_posXSpin == nullptr || m_posYSpin == nullptr || m_rotSpin == nullptr ||
        m_scaleXSpin == nullptr || m_scaleYSpin == nullptr || m_zIndexSpin == nullptr ||
        m_ySortCheck == nullptr || m_nineSliceCheck == nullptr || m_animClipEdit == nullptr ||
        m_areaLocalGCheck == nullptr || m_areaLocalGSpin == nullptr || m_lightRadiusSpin == nullptr ||
        m_shaderTintSpin == nullptr || m_camPixelPerfectCheck == nullptr || m_uiSampleEdit == nullptr ||
        m_sortingLayerCombo == nullptr || m_orderInLayerSpin == nullptr || m_sortPointCombo == nullptr ||
        m_transparencySortCombo == nullptr) {
        return;
    }
    const auto recOpt = m_sceneService->scene2D().getNode2D(m_selectedId);
    if (!recOpt) {
        m_idKindLabel->setText(QStringLiteral("--"));
        return;
    }
    const auto& rec = *recOpt;
    m_refreshing = true;

    {
        QSignalBlocker b1(m_nameEdit);
        QSignalBlocker b2(m_posXSpin);
        QSignalBlocker b3(m_posYSpin);
        QSignalBlocker b4(m_rotSpin);
        QSignalBlocker b5(m_scaleXSpin);
        QSignalBlocker b6(m_scaleYSpin);
        QSignalBlocker b7(m_zIndexSpin);
        QSignalBlocker b8(m_ySortCheck);
        QSignalBlocker b9(m_nineSliceCheck);
        QSignalBlocker b10(m_animClipEdit);
        QSignalBlocker b11(m_areaLocalGCheck);
        QSignalBlocker b12(m_areaLocalGSpin);
        QSignalBlocker b13(m_lightRadiusSpin);
        QSignalBlocker b14(m_shaderTintSpin);
        QSignalBlocker b15(m_camPixelPerfectCheck);
        QSignalBlocker b16(m_uiSampleEdit);
        QSignalBlocker b17(m_sortingLayerCombo);
        QSignalBlocker b18(m_orderInLayerSpin);
        QSignalBlocker b19(m_sortPointCombo);
        QSignalBlocker b20(m_transparencySortCombo);

        m_nameEdit->setText(QString::fromStdString(rec.name));
        m_idKindLabel->setText(QStringLiteral("#%1 (%2)")
            .arg(rec.id.value)
            .arg(QString::fromStdString(engine::toString(rec.kind))));
        m_posXSpin->setValue(rec.transform.positionPx.x);
        m_posYSpin->setValue(rec.transform.positionPx.y);
        m_rotSpin->setValue(rec.transform.rotationDeg);
        m_scaleXSpin->setValue(rec.transform.scale.x);
        m_scaleYSpin->setValue(rec.transform.scale.y);
        m_zIndexSpin->setValue(rec.transform.zIndex);
        int layerIndex = m_sortingLayerCombo->findText(QString::fromStdString(rec.sortingLayer));
        if (layerIndex < 0) {
            m_sortingLayerCombo->addItem(QString::fromStdString(rec.sortingLayer));
            layerIndex = m_sortingLayerCombo->count() - 1;
        }
        if (layerIndex >= 0) {
            m_sortingLayerCombo->setCurrentIndex(layerIndex);
        }
        m_orderInLayerSpin->setValue(rec.orderInLayer);
        const int spIdx = m_sortPointCombo->findData(static_cast<int>(rec.spriteSortPoint));
        if (spIdx >= 0) {
            m_sortPointCombo->setCurrentIndex(spIdx);
        }
        m_ySortCheck->setChecked(rec.transform.ySortEnabled);
        m_nineSliceCheck->setChecked(rec.nineSliceEnabled);
        m_animClipEdit->setText(QString::fromStdString(rec.activeAnimClip));
        m_areaLocalGCheck->setChecked(rec.overrideLocalGravity);
        m_areaLocalGSpin->setValue(rec.localGravityPx);
        m_lightRadiusSpin->setValue(rec.lightRadiusPx);
        m_shaderTintSpin->setValue(rec.shaderTintIntensity);
        m_camPixelPerfectCheck->setChecked(rec.pixelPerfectCamera);
        m_uiSampleEdit->setText(QString::fromStdString(rec.uiSampleText));
    }

    rebuildExportFieldsUI(rec);
    m_refreshing = false;
}

void Scene2DDock::rebuildExportFieldsUI(const engine::Node2DRecord& rec) {
    if (m_exportLayout == nullptr || m_exportContainer == nullptr) return;
    while (QLayoutItem* item = m_exportLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) {
            w->deleteLater();
        }
        delete item;
    }

    const auto exports = core::Script2DVM::parseExports(rec.scriptSource);
    if (exports.empty()) {
        m_exportLayout->addWidget(new QLabel(QStringLiteral("(No @export var declarations on this node)"), m_exportContainer));
        return;
    }

    const core::Node2DId nodeId = rec.id;
    QPointer<Scene2DDock> self(this);
    for (const auto& ev : exports) {
        auto* row = new QWidget(m_exportContainer);
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->addWidget(new QLabel(QString::fromStdString(ev.name + ":"), row));

        const std::string curVal = rec.scriptExportValues.contains(ev.name)
            ? rec.scriptExportValues.at(ev.name)
            : ev.defaultValueStr;

        auto* edit = new QLineEdit(QString::fromStdString(curVal), row);
        QPointer<QLineEdit> editPtr(edit);
        connect(edit, &QLineEdit::editingFinished, this, [self, nodeId, varName = ev.name, editPtr]() {
            if (!self || !editPtr || self->m_sceneService == nullptr || !nodeId.isValid()) return;
            self->m_sceneService->scene2D().setNode2DScriptExport(nodeId, varName, editPtr->text().toStdString());
            emit self->scene2DMutated();
        });
        hl->addWidget(edit, 1);
        m_exportLayout->addWidget(row);
    }
}

bool Scene2DDock::setActiveTool(Viewport2DTool tool) {
    if (!m_toolCombo) return false;
    const int index = m_toolCombo->findData(static_cast<int>(tool));
    if (index < 0) return false;
    m_toolCombo->setCurrentIndex(index);
    m_toolCombo->setFocus(Qt::OtherFocusReason);
    return true;
}

void Scene2DDock::setSelectedAsset(const QString& filePath, const QString& assetTag, const QString& projectRoot) {
    m_selectedAssetPath = filePath;
    m_selectedAssetTag = assetTag;
    m_projectRoot = projectRoot;
    if (m_selectedAssetLabel != nullptr) {
        const QString relative = m_projectRoot.isEmpty() ? filePath : QDir(m_projectRoot).relativeFilePath(filePath);
        m_selectedAssetLabel->setText(QStringLiteral("Asset: %1 (%2)").arg(relative, assetTag));
    }
}

void Scene2DDock::onAssignSelectedAssetClicked() {
    if (m_sceneService == nullptr || !m_selectedId.isValid() || m_selectedAssetPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Assign Asset"),
            QStringLiteral("Select a 2D node and an asset in the Asset Browser first."));
        return;
    }
    auto* node = m_sceneService->scene2D().findNode2DMutable(m_selectedId);
    if (node == nullptr) return;
    const QString relativePath = m_projectRoot.isEmpty()
        ? m_selectedAssetPath : QDir(m_projectRoot).relativeFilePath(m_selectedAssetPath);
    if (m_selectedAssetTag == "Texture") {
        if (node->kind != engine::Node2DKind::Sprite2D && node->kind != engine::Node2DKind::AnimatedSprite2D) {
            QMessageBox::warning(this, QStringLiteral("Incompatible node"),
                QStringLiteral("Select a Sprite2D or AnimatedSprite2D node before assigning a texture."));
            return;
        }
        node->texturePath = relativePath.toStdString();
    } else if (m_selectedAssetTag == "Sprite Frames") {
        if (node->kind != engine::Node2DKind::AnimatedSprite2D) {
            QMessageBox::warning(this, QStringLiteral("Incompatible node"),
                QStringLiteral("SpriteFrames resources can only be assigned to an AnimatedSprite2D node."));
            return;
        }
        std::string error;
        if (!m_sceneService->scene2D().loadSpriteFrames(m_selectedId, m_selectedAssetPath.toUtf8().toStdString(), &error)) {
            QMessageBox::warning(this, QStringLiteral("SpriteFrames import failed"), QString::fromStdString(error));
            return;
        }
        if (auto* refreshed = m_sceneService->scene2D().findNode2DMutable(m_selectedId))
            refreshed->spriteFramesPath = relativePath.toStdString();
    } else {
        QMessageBox::information(this, QStringLiteral("Assign Asset"),
            QStringLiteral("The 2D Scene dock currently supports Texture and Sprite Frames assets."));
        return;
    }
    rebuildTree();
    refreshInspector();
    emit scene2DMutated();
}

void Scene2DDock::onAddNodeClicked() {
    if (m_sceneService == nullptr || m_addKindCombo == nullptr) return;
    const QVariant kindVar = m_addKindCombo->currentData();
    if (!kindVar.isValid()) return;
    const auto kind = static_cast<engine::Node2DKind>(kindVar.toInt());
    const core::Node2DId created = m_sceneService->scene2D().createNode2D(
        kind,
        engine::toString(kind),
        m_selectedId,
        {{320.0f, 320.0f}}
    );
    if (created.isValid()) {
        setSelectedNode2D(created);
        emit node2DSelected(created);
        emit scene2DMutated();
    }
}

void Scene2DDock::onDeleteNodeClicked() {
    if (m_sceneService == nullptr || !m_selectedId.isValid()) return;
    if (m_sceneService->scene2D().destroyNode2D(m_selectedId)) {
        m_selectedId = {};
        rebuildTree();
        refreshInspector();
        emit node2DSelected({});
        emit scene2DMutated();
    }
}

void Scene2DDock::onReparentRootClicked() {
    if (m_sceneService == nullptr || !m_selectedId.isValid()) return;
    if (m_sceneService->scene2D().reparentNode2D(m_selectedId, {})) {
        rebuildTree();
        emit scene2DMutated();
    }
}

void Scene2DDock::onSaveTscnClicked() {
    if (m_sceneService == nullptr) return;
    QPointer<Scene2DDock> self(this);
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save 2D Scene (.tscn)"), QStringLiteral("scene2d.tscn"), QStringLiteral("Godot Scene (*.tscn *.xml)")
    );
    if (!self || path.isEmpty() || self->m_sceneService == nullptr) return;

    std::string err;
    if (self->m_sceneService->scene2D().saveTscnToFile(path.toUtf8().toStdString(), self->m_selectedId, &err)) {
        core::Logger::instance().info("Saved .tscn scene: " + path.toUtf8().toStdString());
    } else if (self) {
        QMessageBox::warning(self, QStringLiteral("Save .tscn Failed"), QString::fromStdString(err));
    }
}

void Scene2DDock::onInstanceTscnClicked() {
    if (m_sceneService == nullptr) return;
    QPointer<Scene2DDock> self(this);
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Instance Nested .tscn Scene"), QString(), QStringLiteral("Godot Scene (*.tscn *.xml)")
    );
    if (!self || path.isEmpty() || self->m_sceneService == nullptr) return;

    std::string err;
    const core::Node2DId rootInst = self->m_sceneService->scene2D().instantiateTscnFromFile(
        path.toUtf8().toStdString(),
        self->m_selectedId,
        {32.0f, 0.0f},
        &err
    );
    if (!self) return;
    if (rootInst.isValid()) {
        self->setSelectedNode2D(rootInst);
        emit self->node2DSelected(rootInst);
        emit self->scene2DMutated();
    } else {
        QMessageBox::warning(self, QStringLiteral("Instance .tscn Failed"), QString::fromStdString(err));
    }
}

void Scene2DDock::onTreeSelectionChanged() {
    if (m_rebuilding || m_tree == nullptr) return;
    const auto items = m_tree->selectedItems();
    if (items.isEmpty() || items.first() == nullptr) return;
    const QVariant nodeIdData = items.first()->data(0, Qt::UserRole);
    if (!nodeIdData.isValid()) return;
    const core::Node2DId id{nodeIdData.toULongLong()};
    m_selectedId = id;
    refreshInspector();
    emit node2DSelected(id);
}

void Scene2DDock::onTreeItemChanged(QTreeWidgetItem* item, int column) {
    if (m_rebuilding || column != 0 || m_sceneService == nullptr || item == nullptr) return;
    const QVariant nodeIdData = item->data(0, Qt::UserRole);
    if (!nodeIdData.isValid()) return;
    const core::Node2DId id{nodeIdData.toULongLong()};
    if (!id.isValid()) return;
    m_sceneService->scene2D().setNode2DVisible(id, item->checkState(0) == Qt::Checked);
    emit scene2DMutated();
}

void Scene2DDock::onInspectorEdited() {
    if (m_refreshing || m_sceneService == nullptr || !m_selectedId.isValid() ||
        m_nameEdit == nullptr || m_posXSpin == nullptr || m_posYSpin == nullptr ||
        m_rotSpin == nullptr || m_scaleXSpin == nullptr || m_scaleYSpin == nullptr ||
        m_zIndexSpin == nullptr || m_sortPointCombo == nullptr || m_sortingLayerCombo == nullptr ||
        m_orderInLayerSpin == nullptr || m_transparencySortCombo == nullptr || m_ySortCheck == nullptr ||
        m_nineSliceCheck == nullptr || m_animClipEdit == nullptr || m_areaLocalGCheck == nullptr ||
        m_areaLocalGSpin == nullptr || m_lightRadiusSpin == nullptr || m_shaderTintSpin == nullptr ||
        m_camPixelPerfectCheck == nullptr || m_uiSampleEdit == nullptr) {
        return;
    }
    auto* node = m_sceneService->scene2D().findNode2DMutable(m_selectedId);
    if (node == nullptr) return;

    node->name = m_nameEdit->text().toStdString();
    node->transform.positionPx.x = static_cast<float>(m_posXSpin->value());
    node->transform.positionPx.y = static_cast<float>(m_posYSpin->value());
    node->transform.rotationDeg = static_cast<float>(m_rotSpin->value());
    node->transform.scale.x = static_cast<float>(m_scaleXSpin->value());
    node->transform.scale.y = static_cast<float>(m_scaleYSpin->value());
    node->transform.zIndex = m_zIndexSpin->value();
    const QVariant spVar = m_sortPointCombo->currentData();
    const auto sortPoint = spVar.isValid()
        ? static_cast<engine::SpriteSortPoint>(spVar.toInt())
        : node->spriteSortPoint;
    m_sceneService->scene2D().setNodeSorting(
        m_selectedId, m_sortingLayerCombo->currentText().toStdString(), m_orderInLayerSpin->value(),
        sortPoint, node->spritePivotPx, node->sortingGroup);
    const QVariant tsVar = m_transparencySortCombo->currentData();
    if (tsVar.isValid()) {
        m_sceneService->scene2D().setTransparencySortMode(
            static_cast<engine::TransparencySortMode>(tsVar.toInt()));
    }
    node->transform.ySortEnabled = m_ySortCheck->isChecked();
    node->nineSliceEnabled = m_nineSliceCheck->isChecked();
    node->activeAnimClip = m_animClipEdit->text().toStdString();
    node->overrideLocalGravity = m_areaLocalGCheck->isChecked();
    node->localGravityPx = static_cast<float>(m_areaLocalGSpin->value());
    node->lightRadiusPx = static_cast<float>(m_lightRadiusSpin->value());
    node->shaderTintIntensity = static_cast<float>(m_shaderTintSpin->value());
    node->pixelPerfectCamera = m_camPixelPerfectCheck->isChecked();
    node->uiSampleText = m_uiSampleEdit->text().toStdString();

    rebuildTree();
    emit scene2DMutated();
}

void Scene2DDock::onToolComboChanged(int index) {
    if (index < 0 || m_toolCombo == nullptr) return;
    const QVariant toolData = m_toolCombo->currentData();
    if (!toolData.isValid()) return;
    emit toolChanged(static_cast<Viewport2DTool>(toolData.toInt()));
}

} // namespace irrcry::editor
