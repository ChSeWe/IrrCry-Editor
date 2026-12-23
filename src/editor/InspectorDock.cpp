#include "editor/InspectorDock.h"
#include "editor/EditorIconCatalog.h"
#include "editor/UndoCommands.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSize>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

namespace irrcry::editor {

namespace {
constexpr int kLayerIdRole = Qt::UserRole;
} // namespace

InspectorDock::InspectorDock(
    engine::IrrlichtSceneService* sceneService,
    QUndoStack* undoStack,
    QWidget* parent
)
    : QWidget(parent)
    , m_sceneService(sceneService)
    , m_undoStack(undoStack) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(4, 4, 4, 4);
    rootLayout->setSpacing(4);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    rootLayout->addWidget(m_tabs);

    buildPropertiesTab();
    buildComponentsTab();
    buildMaterialTab();
    buildObjectsTab();
    buildLayersTab();

    refreshFromService();
    refreshLayersTab();
}

void InspectorDock::buildPropertiesTab() {
    auto* page = new QWidget(m_tabs);
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(8, 8, 8, 8);
    pageLayout->setSpacing(8);

    m_emptyHintLabel = new QLabel(
        QStringLiteral("Select an entity in the Viewport or Scene Explorer to inspect properties."),
        page
    );
    m_emptyHintLabel->setWordWrap(true);
    m_emptyHintLabel->setObjectName(QStringLiteral("MutedHintLabel"));
    pageLayout->addWidget(m_emptyHintLabel);

    m_propsContent = new QWidget(page);
    auto* propsLayout = new QVBoxLayout(m_propsContent);
    propsLayout->setContentsMargins(0, 0, 0, 0);
    propsLayout->setSpacing(8);

    auto* identityBox = new QGroupBox(QStringLiteral("Entity Identity"), m_propsContent);
    auto* identityForm = new QFormLayout(identityBox);

    m_nameEdit = new QLineEdit(identityBox);
    connect(m_nameEdit, &QLineEdit::editingFinished, this, &InspectorDock::onNameEditingFinished);

    m_idLabel = new QLabel(QStringLiteral("-"), identityBox);
    m_kindLabel = new QLabel(QStringLiteral("-"), identityBox);

    m_layerCombo = new QComboBox(identityBox);
    connect(m_layerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &InspectorDock::onLayerComboChanged);

    m_visibleCheck = new QCheckBox(QStringLiteral("Visible in Scene"), identityBox);
    connect(m_visibleCheck, &QCheckBox::toggled, this, &InspectorDock::onVisibleToggled);

    identityForm->addRow(QStringLiteral("Name:"), m_nameEdit);
    identityForm->addRow(QStringLiteral("EntityId:"), m_idLabel);
    identityForm->addRow(QStringLiteral("Kind:"), m_kindLabel);
    identityForm->addRow(QStringLiteral("Layer:"), m_layerCombo);
    identityForm->addRow(QStringLiteral("Render:"), m_visibleCheck);
    propsLayout->addWidget(identityBox);

    auto* transformBox = new QGroupBox(QStringLiteral("Transform"), m_propsContent);
    auto* transformForm = new QFormLayout(transformBox);

    auto makeVec3Row = [&](std::array<QDoubleSpinBox*, 3>& spins, double minV, double maxV, double step) {
        auto* row = new QWidget(transformBox);
        auto* hbox = new QHBoxLayout(row);
        hbox->setContentsMargins(0, 0, 0, 0);
        hbox->setSpacing(4);
        const char* prefixes[3] = {"X:", "Y:", "Z:"};
        for (int i = 0; i < 3; ++i) {
            auto* spin = new QDoubleSpinBox(row);
            spin->setPrefix(QString::fromUtf8(prefixes[i]));
            spin->setRange(minV, maxV);
            spin->setSingleStep(step);
            spin->setDecimals(2);
            connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                    this, &InspectorDock::onTransformSpinChanged);
            spins[static_cast<std::size_t>(i)] = spin;
            hbox->addWidget(spin);
        }
        return row;
    };

    transformForm->addRow(QStringLiteral("Position:"), makeVec3Row(m_posSpins, -100000.0, 100000.0, 0.25));
    transformForm->addRow(QStringLiteral("Rotation:"), makeVec3Row(m_rotSpins, -3600.0, 3600.0, 5.0));
    transformForm->addRow(QStringLiteral("Scale:"), makeVec3Row(m_scaleSpins, 0.01, 1000.0, 0.1));
    propsLayout->addWidget(transformBox);

    m_deleteButton = new QPushButton(QStringLiteral("Delete Entity"), m_propsContent);
    icons::applyButtonIcon(m_deleteButton, QStringLiteral("delete"), QStringLiteral("Delete selected entity"), 16);
    connect(m_deleteButton, &QPushButton::clicked, this, &InspectorDock::onDeleteClicked);
    propsLayout->addWidget(m_deleteButton);

    pageLayout->addWidget(m_propsContent);
    pageLayout->addStretch(1);
    m_tabs->addTab(page, icons::get(QStringLiteral("object_reference")), QStringLiteral("Properties"));
}

void InspectorDock::buildComponentsTab() {
    auto* scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    auto* page = new QWidget(scroll);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    auto* addRow = new QHBoxLayout();
    m_addCompCombo = new QComboBox(page);
    m_addCompCombo->addItem(QStringLiteral("RigidBody (CryPhysics)"), static_cast<int>(core::ComponentKind::RigidBody));
    m_addCompCombo->addItem(QStringLiteral("TriggerVolume"), static_cast<int>(core::ComponentKind::TriggerVolume));
    m_addCompCombo->addItem(QStringLiteral("AudioSource (ACE)"), static_cast<int>(core::ComponentKind::AudioSource));
    m_addCompCombo->addItem(QStringLiteral("AIBehavior (MNM/BT)"), static_cast<int>(core::ComponentKind::AIBehavior));
    m_addCompCombo->addItem(QStringLiteral("ClothWind (vCloth)"), static_cast<int>(core::ComponentKind::ClothWind));

    m_addCompBtn = new QPushButton(QStringLiteral("+ Add"), page);
    m_remCompBtn = new QPushButton(QStringLiteral("Remove"), page);
    icons::applyButtonIcon(m_addCompBtn, QStringLiteral("add"), QStringLiteral("Add component"), 16);
    icons::applyButtonIcon(m_remCompBtn, QStringLiteral("delete"), QStringLiteral("Remove component"), 16);
    connect(m_addCompBtn, &QPushButton::clicked, this, &InspectorDock::onAddComponentClicked);
    connect(m_remCompBtn, &QPushButton::clicked, this, &InspectorDock::onRemoveComponentClicked);
    addRow->addWidget(m_addCompCombo, 1);
    addRow->addWidget(m_addCompBtn);
    addRow->addWidget(m_remCompBtn);
    layout->addLayout(addRow);

    m_compList = new QListWidget(page);
    m_compList->setMaximumHeight(95);
    layout->addWidget(m_compList);

    auto* paramBox = new QGroupBox(QStringLiteral("Attached Component Settings"), page);
    auto* form = new QFormLayout(paramBox);

    m_rbMassSpin = new QDoubleSpinBox(paramBox);
    m_rbMassSpin->setRange(0.1, 10000.0);
    m_rbMassSpin->setValue(10.0);
    m_rbStaticCheck = new QCheckBox(QStringLiteral("Static RigidBody"), paramBox);
    m_rbGravityCheck = new QCheckBox(QStringLiteral("Use Gravity"), paramBox);
    m_trigEventEdit = new QLineEdit(paramBox);
    m_audioTriggerEdit = new QLineEdit(paramBox);
    m_aiSpeedSpin = new QDoubleSpinBox(paramBox);
    m_aiSpeedSpin->setRange(0.1, 50.0);
    m_aiSpeedSpin->setValue(3.5);
    m_aiTargetXSpin = new QDoubleSpinBox(paramBox);
    m_aiTargetXSpin->setRange(-500.0, 500.0);
    m_aiTargetZSpin = new QDoubleSpinBox(paramBox);
    m_aiTargetZSpin->setRange(-500.0, 500.0);
    m_clothSensSpin = new QDoubleSpinBox(paramBox);
    m_clothSensSpin->setRange(0.0, 10.0);
    m_clothSensSpin->setValue(1.0);
    m_compEnabledCheck = new QCheckBox(QStringLiteral("Components Active"), paramBox);
    m_compEnabledCheck->setChecked(true);

    form->addRow(m_compEnabledCheck);
    form->addRow(QStringLiteral("RB Mass:"), m_rbMassSpin);
    form->addRow(m_rbStaticCheck);
    form->addRow(m_rbGravityCheck);
    form->addRow(QStringLiteral("Trigger Event:"), m_trigEventEdit);
    form->addRow(QStringLiteral("Audio Trigger:"), m_audioTriggerEdit);
    form->addRow(QStringLiteral("AI Speed:"), m_aiSpeedSpin);
    form->addRow(QStringLiteral("AI Target X:"), m_aiTargetXSpin);
    form->addRow(QStringLiteral("AI Target Z:"), m_aiTargetZSpin);
    form->addRow(QStringLiteral("vCloth Wind:"), m_clothSensSpin);

    connect(m_compEnabledCheck, &QCheckBox::toggled, this, &InspectorDock::onComponentParamChanged);
    connect(m_rbMassSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorDock::onComponentParamChanged);
    connect(m_rbStaticCheck, &QCheckBox::toggled, this, &InspectorDock::onComponentParamChanged);
    connect(m_rbGravityCheck, &QCheckBox::toggled, this, &InspectorDock::onComponentParamChanged);
    connect(m_trigEventEdit, &QLineEdit::editingFinished, this, &InspectorDock::onComponentParamChanged);
    connect(m_audioTriggerEdit, &QLineEdit::editingFinished, this, &InspectorDock::onComponentParamChanged);
    connect(m_aiSpeedSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorDock::onComponentParamChanged);
    connect(m_aiTargetXSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorDock::onComponentParamChanged);
    connect(m_aiTargetZSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorDock::onComponentParamChanged);
    connect(m_clothSensSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorDock::onComponentParamChanged);

    layout->addWidget(paramBox);
    layout->addStretch(1);
    scroll->setWidget(page);
    m_tabs->addTab(scroll, icons::get(QStringLiteral("plugin_puzzle")), QStringLiteral("Components"));
}

void InspectorDock::buildMaterialTab() {
    auto* scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    auto* page = new QWidget(scroll);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);

    auto* matBox = new QGroupBox(QStringLiteral("PBR / Surface Material Editor"), page);
    auto* form = new QFormLayout(matBox);

    auto makeRgbRow = [&](QSpinBox*& r, QSpinBox*& g, QSpinBox*& b) {
        auto* w = new QWidget(matBox);
        auto* hb = new QHBoxLayout(w);
        hb->setContentsMargins(0, 0, 0, 0);
        auto makeChan = [&](const QString& prefix) {
            auto* s = new QSpinBox(w);
            s->setRange(0, 255);
            s->setPrefix(prefix);
            connect(s, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorDock::onMaterialParamChanged);
            hb->addWidget(s);
            return s;
        };
        r = makeChan(QStringLiteral("R:"));
        g = makeChan(QStringLiteral("G:"));
        b = makeChan(QStringLiteral("B:"));
        return w;
    };

    form->addRow(QStringLiteral("Diffuse RGB:"), makeRgbRow(m_diffR, m_diffG, m_diffB));
    {
        auto* w = new QWidget(matBox);
        auto* hb = new QHBoxLayout(w);
        hb->setContentsMargins(0, 0, 0, 0);
        m_diffA = new QSpinBox(w);
        m_diffA->setRange(0, 255);
        m_diffA->setPrefix(QStringLiteral("A:"));
        connect(m_diffA, qOverload<int>(&QSpinBox::valueChanged), this, &InspectorDock::onMaterialParamChanged);
        hb->addWidget(m_diffA);
        form->addRow(QStringLiteral("Diffuse Alpha:"), w);
    }
    form->addRow(QStringLiteral("Ambient RGB:"), makeRgbRow(m_ambientR, m_ambientG, m_ambientB));
    form->addRow(QStringLiteral("Specular RGB:"), makeRgbRow(m_specularR, m_specularG, m_specularB));
    form->addRow(QStringLiteral("Emissive RGB:"), makeRgbRow(m_emissiveR, m_emissiveG, m_emissiveB));

    m_shininessSpin = new QDoubleSpinBox(matBox);
    m_shininessSpin->setRange(0.0, 128.0);
    m_shininessSpin->setValue(32.0);
    connect(m_shininessSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &InspectorDock::onMaterialParamChanged);
    form->addRow(QStringLiteral("Shininess:"), m_shininessSpin);

    m_matLightCheck = new QCheckBox(QStringLiteral("Enable Lighting"), matBox);
    m_matWireCheck = new QCheckBox(QStringLiteral("Wireframe"), matBox);
    m_matCullCheck = new QCheckBox(QStringLiteral("Backface Culling"), matBox);
    m_matTransCheck = new QCheckBox(QStringLiteral("Additive Transparency"), matBox);
    connect(m_matLightCheck, &QCheckBox::toggled, this, &InspectorDock::onMaterialParamChanged);
    connect(m_matWireCheck, &QCheckBox::toggled, this, &InspectorDock::onMaterialParamChanged);
    connect(m_matCullCheck, &QCheckBox::toggled, this, &InspectorDock::onMaterialParamChanged);
    connect(m_matTransCheck, &QCheckBox::toggled, this, &InspectorDock::onMaterialParamChanged);

    form->addRow(m_matLightCheck);
    form->addRow(m_matWireCheck);
    form->addRow(m_matCullCheck);
    form->addRow(m_matTransCheck);

    auto* texRow = new QHBoxLayout();
    m_matTextureEdit = new QLineEdit(matBox);
    m_matTextureEdit->setPlaceholderText(QStringLiteral("Diffuse texture path..."));
    connect(m_matTextureEdit, &QLineEdit::editingFinished, this, &InspectorDock::onMaterialParamChanged);
    auto* browseBtn = new QPushButton(QStringLiteral("Browse"), matBox);
    icons::applyButtonIcon(browseBtn, QStringLiteral("open_folder"), QStringLiteral("Browse for diffuse texture"), 16);
    connect(browseBtn, &QPushButton::clicked, this, &InspectorDock::onBrowseTextureClicked);
    texRow->addWidget(m_matTextureEdit, 1);
    texRow->addWidget(browseBtn);
    form->addRow(QStringLiteral("Texture:"), texRow);

    auto addTextureLayer = [this, &form, matBox](const QString& label, QLineEdit*& edit, const QString& hint) {
        edit = new QLineEdit(matBox);
        edit->setPlaceholderText(hint);
        connect(edit, &QLineEdit::editingFinished, this, &InspectorDock::onMaterialParamChanged);
        form->addRow(label, edit);
    };
    addTextureLayer(QStringLiteral("Texture Layer 1:"), m_matTexture2Edit, QStringLiteral("Normal / specular map..."));
    addTextureLayer(QStringLiteral("Texture Layer 2:"), m_matTexture3Edit, QStringLiteral("Detail / light map..."));
    addTextureLayer(QStringLiteral("Texture Layer 3:"), m_matTexture4Edit, QStringLiteral("Further texture unit..."));

    layout->addWidget(matBox);
    layout->addStretch(1);
    scroll->setWidget(page);
    m_tabs->addTab(scroll, icons::get(QStringLiteral("material_asset")), QStringLiteral("Material"));
}

void InspectorDock::buildObjectsTab() {
    auto* scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    auto* page = new QWidget(scroll);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    auto* primitivesBox = new QGroupBox(QStringLiteral("CryDesigner & Scene Primitives"), page);
    auto* primLayout = new QVBoxLayout(primitivesBox);
    primLayout->setSpacing(5);

    auto addCreateBtn = [&](const QString& label, engine::EntityKind kind, QVBoxLayout* targetLayout) {
        auto* btn = new QPushButton(label, page);
        QString iconId = QStringLiteral("primitive_cube");
        switch (kind) {
        case engine::EntityKind::Sphere: iconId = QStringLiteral("material_preview"); break;
        case engine::EntityKind::Cylinder: iconId = QStringLiteral("wireframe_mesh"); break;
        case engine::EntityKind::Plane: iconId = QStringLiteral("layout_grid"); break;
        case engine::EntityKind::WaterVolume: iconId = QStringLiteral("terrain"); break;
        case engine::EntityKind::ParticleEmitter: iconId = QStringLiteral("particle_emitter"); break;
        case engine::EntityKind::Decal: iconId = QStringLiteral("decal_stamp"); break;
        case engine::EntityKind::PointLight: iconId = QStringLiteral("point_light"); break;
        case engine::EntityKind::Empty: iconId = QStringLiteral("object_reference"); break;
        default: break;
        }
        icons::applyButtonIcon(btn, iconId, label, 16);
        connect(btn, &QPushButton::clicked, this, [this, kind]() {
            spawnPrimitive(kind);
        });
        targetLayout->addWidget(btn);
    };

    addCreateBtn(QStringLiteral("+ Box / Cube (CSG Block)"), engine::EntityKind::Cube, primLayout);
    addCreateBtn(QStringLiteral("+ Sphere"), engine::EntityKind::Sphere, primLayout);
    addCreateBtn(QStringLiteral("+ Cylinder"), engine::EntityKind::Cylinder, primLayout);
    addCreateBtn(QStringLiteral("+ Plane / Brush Slab"), engine::EntityKind::Plane, primLayout);
    layout->addWidget(primitivesBox);

    auto* worldBox = new QGroupBox(QStringLiteral("World, FX & Lighting"), page);
    auto* worldLayout = new QVBoxLayout(worldBox);
    worldLayout->setSpacing(5);
    addCreateBtn(QStringLiteral("+ Water Volume (Ocean Wave)"), engine::EntityKind::WaterVolume, worldLayout);
    addCreateBtn(QStringLiteral("+ Particle Emitter (CPU FX)"), engine::EntityKind::ParticleEmitter, worldLayout);
    addCreateBtn(QStringLiteral("+ Decal Surface"), engine::EntityKind::Decal, worldLayout);
    addCreateBtn(QStringLiteral("+ Point Light"), engine::EntityKind::PointLight, worldLayout);
    addCreateBtn(QStringLiteral("+ Empty / Trigger Helper"), engine::EntityKind::Empty, worldLayout);
    layout->addWidget(worldBox);

    layout->addStretch(1);
    scroll->setWidget(page);
    m_tabs->addTab(scroll, icons::get(QStringLiteral("primitive_cube")), QStringLiteral("Objects"));
}

void InspectorDock::buildLayersTab() {
    auto* page = new QWidget(m_tabs);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    m_layersTree = new QTreeWidget(page);
    m_layersTree->setHeaderLabels({QStringLiteral("Layer"), QStringLiteral("Visible"), QStringLiteral("Frozen")});
    m_layersTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_layersTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_layersTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_layersTree->setRootIsDecorated(false);
    connect(m_layersTree, &QTreeWidget::itemChanged, this, &InspectorDock::onLayerTableItemChanged);

    layout->addWidget(m_layersTree, 1);

    auto* hint = new QLabel(
        QStringLiteral("Frozen layers prevent accidental raycast picking in the 3D viewport."),
        page
    );
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("MutedHintLabel"));
    layout->addWidget(hint);

    m_tabs->addTab(page, icons::get(QStringLiteral("layer_stack")), QStringLiteral("Layers"));
    m_tabs->setIconSize(QSize(18, 18));
}

void InspectorDock::setSelectedEntity(core::EntityId entityId) {
    m_selectedEntity = entityId;
    refreshFromService();
}

void InspectorDock::refreshFromService() {
    if (m_propsContent == nullptr || m_emptyHintLabel == nullptr) return;

    m_isRefreshing = true;

    std::optional<engine::SceneEntityRecord> record;
    if (m_sceneService != nullptr && m_selectedEntity.isValid()) {
        record = m_sceneService->getEntity(m_selectedEntity);
    }

    if (!record) {
        m_propsContent->setVisible(false);
        m_emptyHintLabel->setVisible(true);
        refreshComponentsTab();
        refreshMaterialTab(std::nullopt);
        m_isRefreshing = false;
        return;
    }

    m_emptyHintLabel->setVisible(false);
    m_propsContent->setVisible(true);

    if (m_nameEdit != nullptr && m_idLabel != nullptr && m_kindLabel != nullptr &&
        m_visibleCheck != nullptr && m_layerCombo != nullptr) {
        QSignalBlocker bName(m_nameEdit);
        QSignalBlocker bVis(m_visibleCheck);
        QSignalBlocker bLayer(m_layerCombo);

        m_nameEdit->setText(QString::fromStdString(record->name));
        m_idLabel->setText(QStringLiteral("#%1").arg(record->id.value));
        m_kindLabel->setText(QString::fromStdString(engine::toString(record->kind)));
        m_visibleCheck->setChecked(record->visible);

        m_layerCombo->clear();
        int activeIdx = 0;
        const auto layers = m_sceneService->layers();
        for (int i = 0; i < static_cast<int>(layers.size()); ++i) {
            const auto& layer = layers[static_cast<std::size_t>(i)];
            m_layerCombo->addItem(QString::fromStdString(layer.name), static_cast<qulonglong>(layer.id.value));
            if (layer.id == record->layerId) activeIdx = i;
        }
        if (m_layerCombo->count() > 0) {
            m_layerCombo->setCurrentIndex(activeIdx);
        }
    }

    auto setSpinTriple = [](std::array<QDoubleSpinBox*, 3>& spins, const core::Vec3& v) {
        const float vals[3] = {v.x, v.y, v.z};
        for (int i = 0; i < 3; ++i) {
            QDoubleSpinBox* s = spins[static_cast<std::size_t>(i)];
            if (s == nullptr) continue;
            QSignalBlocker blocker(s);
            s->setValue(static_cast<double>(vals[i]));
        }
    };

    setSpinTriple(m_posSpins, record->transform.position);
    setSpinTriple(m_rotSpins, record->transform.rotationEulerDeg);
    setSpinTriple(m_scaleSpins, record->transform.scale);

    refreshComponentsTab();
    refreshMaterialTab(record);

    m_isRefreshing = false;
}

void InspectorDock::refreshComponentsTab() {
    if (m_compList == nullptr || m_sceneService == nullptr ||
        m_addCompBtn == nullptr || m_remCompBtn == nullptr ||
        m_rbMassSpin == nullptr || m_rbStaticCheck == nullptr || m_rbGravityCheck == nullptr ||
        m_trigEventEdit == nullptr || m_audioTriggerEdit == nullptr || m_aiSpeedSpin == nullptr ||
        m_aiTargetXSpin == nullptr || m_aiTargetZSpin == nullptr || m_clothSensSpin == nullptr ||
        m_compEnabledCheck == nullptr) {
        return;
    }

    QSignalBlocker b1(m_rbMassSpin), b2(m_rbStaticCheck), b3(m_rbGravityCheck),
                   b4(m_trigEventEdit), b5(m_audioTriggerEdit), b6(m_aiSpeedSpin),
                   b7(m_aiTargetXSpin), b8(m_aiTargetZSpin), b9(m_clothSensSpin),
                   b10(m_compEnabledCheck);

    m_compList->clear();
    const bool valid = m_selectedEntity.isValid();
    m_addCompBtn->setEnabled(valid);
    m_remCompBtn->setEnabled(valid);
    if (!valid) return;

    const auto& reg = m_sceneService->components();
    for (const auto& c : reg.componentsForEntity(m_selectedEntity)) {
        if (!c) continue;
        auto* item = new QListWidgetItem(QString::fromStdString(c->displayName()), m_compList);
        item->setData(Qt::UserRole, static_cast<int>(c->kind()));
    }

    if (auto* rb = reg.findComponent<core::RigidBodyComponent>(m_selectedEntity)) {
        m_rbMassSpin->setValue(rb->mass);
        m_rbStaticCheck->setChecked(rb->isStatic);
        m_rbGravityCheck->setChecked(rb->useGravity);
        m_compEnabledCheck->setChecked(rb->enabled);
    }
    if (auto* tv = reg.findComponent<core::TriggerVolumeComponent>(m_selectedEntity)) {
        m_trigEventEdit->setText(QString::fromStdString(tv->eventName));
    }
    if (auto* as = reg.findComponent<core::AudioSourceComponent>(m_selectedEntity)) {
        m_audioTriggerEdit->setText(QString::fromStdString(as->audioTrigger));
    }
    if (auto* ai = reg.findComponent<core::AIBehaviorComponent>(m_selectedEntity)) {
        m_aiSpeedSpin->setValue(ai->moveSpeed);
        m_aiTargetXSpin->setValue(ai->patrolTarget.x);
        m_aiTargetZSpin->setValue(ai->patrolTarget.z);
    }
    if (auto* cw = reg.findComponent<core::ClothWindComponent>(m_selectedEntity)) {
        m_clothSensSpin->setValue(cw->windSensitivity);
    }
}

void InspectorDock::refreshMaterialTab(const std::optional<engine::SceneEntityRecord>& record) {
    if (m_diffR == nullptr || m_diffG == nullptr || m_diffB == nullptr || m_diffA == nullptr ||
        m_ambientR == nullptr || m_ambientG == nullptr || m_ambientB == nullptr ||
        m_specularR == nullptr || m_specularG == nullptr || m_specularB == nullptr ||
        m_emissiveR == nullptr || m_emissiveG == nullptr || m_emissiveB == nullptr ||
        m_shininessSpin == nullptr || m_matWireCheck == nullptr || m_matLightCheck == nullptr ||
        m_matCullCheck == nullptr || m_matTransCheck == nullptr || m_matTextureEdit == nullptr ||
        m_matTexture2Edit == nullptr || m_matTexture3Edit == nullptr || m_matTexture4Edit == nullptr) {
        return;
    }
    QSignalBlocker b1(m_diffR), b2(m_diffG), b3(m_diffB), b3a(m_diffA),
                   b3b(m_ambientR), b3c(m_ambientG), b3d(m_ambientB),
                   b3e(m_specularR), b3f(m_specularG), b3g(m_specularB),
                   b4(m_emissiveR), b5(m_emissiveG), b6(m_emissiveB),
                   b7(m_shininessSpin), b8(m_matWireCheck), b9(m_matLightCheck),
                   b10(m_matCullCheck), b11(m_matTransCheck), b12(m_matTextureEdit),
                   b13(m_matTexture2Edit), b14(m_matTexture3Edit), b15(m_matTexture4Edit);

    if (!record) return;
    const auto& m = record->material;
    m_diffR->setValue(m.diffuseR);
    m_diffG->setValue(m.diffuseG);
    m_diffB->setValue(m.diffuseB);
    m_diffA->setValue(m.diffuseA);
    m_ambientR->setValue(m.ambientR);
    m_ambientG->setValue(m.ambientG);
    m_ambientB->setValue(m.ambientB);
    m_specularR->setValue(m.specularR);
    m_specularG->setValue(m.specularG);
    m_specularB->setValue(m.specularB);
    m_emissiveR->setValue(m.emissiveR);
    m_emissiveG->setValue(m.emissiveG);
    m_emissiveB->setValue(m.emissiveB);
    m_shininessSpin->setValue(m.shininess);
    m_matWireCheck->setChecked(m.wireframe);
    m_matLightCheck->setChecked(m.lighting);
    m_matCullCheck->setChecked(m.backfaceCulling);
    m_matTransCheck->setChecked(m.transparent);
    m_matTextureEdit->setText(QString::fromStdString(m.texturePath));
    m_matTexture2Edit->setText(QString::fromStdString(m.textureLayer(1)));
    m_matTexture3Edit->setText(QString::fromStdString(m.textureLayer(2)));
    m_matTexture4Edit->setText(QString::fromStdString(m.textureLayer(3)));
}

void InspectorDock::refreshLayersTab() {
    if (m_sceneService == nullptr || m_layersTree == nullptr) return;

    QSignalBlocker blocker(m_layersTree);
    m_layersTree->clear();

    for (const auto& layer : m_sceneService->layers()) {
        auto* item = new QTreeWidgetItem(m_layersTree);
        item->setText(0, QString::fromStdString(layer.name));
        item->setData(0, kLayerIdRole, static_cast<qulonglong>(layer.id.value));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(1, layer.visible ? Qt::Checked : Qt::Unchecked);
        item->setCheckState(2, layer.frozen ? Qt::Checked : Qt::Unchecked);
    }
}

void InspectorDock::onNameEditingFinished() {
    if (m_isRefreshing || m_sceneService == nullptr || m_nameEdit == nullptr || !m_selectedEntity.isValid()) return;
    const auto rec = m_sceneService->getEntity(m_selectedEntity);
    if (!rec) return;
    const std::string newName = m_nameEdit->text().trimmed().toStdString();
    if (newName.empty() || newName == rec->name) return;

    if (m_undoStack != nullptr) {
        QPointer<InspectorDock> self(this);
        m_undoStack->push(new SetEntityNameCommand(
            m_sceneService, m_selectedEntity, rec->name, newName,
            [self](core::EntityId id) {
                if (!self) return;
                self->refreshFromService();
                emit self->entityMutated(id);
            },
            m_projectDeltaSink
        ));
    }
}

void InspectorDock::onVisibleToggled(bool checked) {
    if (m_isRefreshing || m_sceneService == nullptr || !m_selectedEntity.isValid()) return;
    const auto rec = m_sceneService->getEntity(m_selectedEntity);
    if (!rec || rec->visible == checked) return;

    if (m_undoStack != nullptr) {
        QPointer<InspectorDock> self(this);
        m_undoStack->push(new SetEntityVisibleCommand(
            m_sceneService, m_selectedEntity, rec->visible, checked,
            [self](core::EntityId id) {
                if (!self) return;
                self->refreshFromService();
                emit self->entityMutated(id);
            },
            m_projectDeltaSink
        ));
    }
}

void InspectorDock::onLayerComboChanged(int index) {
    if (m_isRefreshing || index < 0 || m_sceneService == nullptr || m_layerCombo == nullptr ||
        !m_selectedEntity.isValid()) {
        return;
    }
    const auto rec = m_sceneService->getEntity(m_selectedEntity);
    if (!rec) return;
    const QVariant itemData = m_layerCombo->itemData(index);
    if (!itemData.isValid()) return;
    const core::LayerId newLayerId{itemData.toULongLong()};
    if (!newLayerId.isValid() || newLayerId == rec->layerId) return;

    if (m_undoStack != nullptr) {
        QPointer<InspectorDock> self(this);
        m_undoStack->push(new SetEntityLayerCommand(
            m_sceneService, m_selectedEntity, rec->layerId, newLayerId,
            [self]() {
                if (!self) return;
                emit self->sceneStructureChanged();
            },
            [self](core::EntityId id) {
                if (!self) return;
                self->refreshFromService();
                emit self->entityMutated(id);
            },
            m_projectDeltaSink
        ));
    }
}

void InspectorDock::onTransformSpinChanged() {
    if (m_isRefreshing || m_sceneService == nullptr || !m_selectedEntity.isValid()) return;
    for (int i = 0; i < 3; ++i) {
        if (m_posSpins[static_cast<std::size_t>(i)] == nullptr ||
            m_rotSpins[static_cast<std::size_t>(i)] == nullptr ||
            m_scaleSpins[static_cast<std::size_t>(i)] == nullptr) {
            return;
        }
    }
    const auto rec = m_sceneService->getEntity(m_selectedEntity);
    if (!rec) return;

    core::Transform nextTf;
    nextTf.position = {
        static_cast<float>(m_posSpins[0]->value()),
        static_cast<float>(m_posSpins[1]->value()),
        static_cast<float>(m_posSpins[2]->value())
    };
    nextTf.rotationEulerDeg = {
        static_cast<float>(m_rotSpins[0]->value()),
        static_cast<float>(m_rotSpins[1]->value()),
        static_cast<float>(m_rotSpins[2]->value())
    };
    nextTf.scale = {
        static_cast<float>(m_scaleSpins[0]->value()),
        static_cast<float>(m_scaleSpins[1]->value()),
        static_cast<float>(m_scaleSpins[2]->value())
    };

    if (nextTf == rec->transform) return;

    if (m_undoStack != nullptr) {
        QPointer<InspectorDock> self(this);
        m_undoStack->push(new SetTransformCommand(
            m_sceneService, m_selectedEntity, rec->transform, nextTf,
            [self](core::EntityId id) {
                if (!self) return;
                self->refreshFromService();
                emit self->entityMutated(id);
            },
            true,
            m_projectDeltaSink
        ));
    }
}

void InspectorDock::onDeleteClicked() {
    if (m_sceneService == nullptr || m_undoStack == nullptr || !m_selectedEntity.isValid()) return;
    const auto rec = m_sceneService->getEntity(m_selectedEntity);
    if (!rec) return;

    QPointer<InspectorDock> self(this);
    m_undoStack->push(new DeleteEntityCommand(
        m_sceneService, *rec,
        [self]() {
            if (!self) return;
            emit self->sceneStructureChanged();
        },
        [self](core::EntityId id) {
            if (!self) return;
            self->setSelectedEntity(id);
            emit self->entitySelected(id);
        },
        m_projectDeltaSink
    ));
}

void InspectorDock::onLayerTableItemChanged(QTreeWidgetItem* item, int column) {
    if (m_sceneService == nullptr || item == nullptr) return;
    const QVariant itemData = item->data(0, kLayerIdRole);
    if (!itemData.isValid()) return;
    const core::LayerId layerId{itemData.toULongLong()};
    if (!layerId.isValid()) return;
    if (column == 1) {
        m_sceneService->setLayerVisible(layerId, item->checkState(1) == Qt::Checked);
        emit sceneStructureChanged();
    } else if (column == 2) {
        m_sceneService->setLayerFrozen(layerId, item->checkState(2) == Qt::Checked);
        emit sceneStructureChanged();
    }
}

void InspectorDock::onAddComponentClicked() {
    if (m_sceneService == nullptr || m_addCompCombo == nullptr || !m_selectedEntity.isValid()) return;
    const QVariant itemData = m_addCompCombo->currentData();
    if (!itemData.isValid()) return;
    const auto kind = static_cast<core::ComponentKind>(itemData.toInt());
    m_sceneService->components().addComponentByKind(m_selectedEntity, kind);
    refreshComponentsTab();
}

void InspectorDock::onRemoveComponentClicked() {
    if (m_sceneService == nullptr || m_compList == nullptr || !m_selectedEntity.isValid()) return;
    auto* cur = m_compList->currentItem();
    if (cur == nullptr) return;
    const QVariant itemData = cur->data(Qt::UserRole);
    if (!itemData.isValid()) return;
    const auto kind = static_cast<core::ComponentKind>(itemData.toInt());
    m_sceneService->components().removeComponent(m_selectedEntity, kind);
    refreshComponentsTab();
}

void InspectorDock::onComponentParamChanged() {
    if (m_isRefreshing || m_sceneService == nullptr || !m_selectedEntity.isValid() ||
        m_compEnabledCheck == nullptr || m_rbMassSpin == nullptr || m_rbStaticCheck == nullptr ||
        m_rbGravityCheck == nullptr || m_trigEventEdit == nullptr || m_audioTriggerEdit == nullptr ||
        m_aiSpeedSpin == nullptr || m_aiTargetXSpin == nullptr || m_aiTargetZSpin == nullptr ||
        m_clothSensSpin == nullptr) {
        return;
    }
    auto& reg = m_sceneService->components();
    const bool en = m_compEnabledCheck->isChecked();

    if (auto* rb = reg.findComponent<core::RigidBodyComponent>(m_selectedEntity)) {
        rb->enabled = en;
        rb->mass = static_cast<float>(m_rbMassSpin->value());
        rb->isStatic = m_rbStaticCheck->isChecked();
        rb->useGravity = m_rbGravityCheck->isChecked();
    }
    if (auto* tv = reg.findComponent<core::TriggerVolumeComponent>(m_selectedEntity)) {
        tv->enabled = en;
        tv->eventName = m_trigEventEdit->text().trimmed().toStdString();
    }
    if (auto* as = reg.findComponent<core::AudioSourceComponent>(m_selectedEntity)) {
        as->enabled = en;
        as->audioTrigger = m_audioTriggerEdit->text().trimmed().toStdString();
    }
    if (auto* ai = reg.findComponent<core::AIBehaviorComponent>(m_selectedEntity)) {
        ai->enabled = en;
        ai->moveSpeed = static_cast<float>(m_aiSpeedSpin->value());
        ai->patrolTarget.x = static_cast<float>(m_aiTargetXSpin->value());
        ai->patrolTarget.z = static_cast<float>(m_aiTargetZSpin->value());
    }
    if (auto* cw = reg.findComponent<core::ClothWindComponent>(m_selectedEntity)) {
        cw->enabled = en;
        cw->windSensitivity = static_cast<float>(m_clothSensSpin->value());
    }
}

void InspectorDock::onMaterialParamChanged() {
    if (m_isRefreshing || m_sceneService == nullptr || !m_selectedEntity.isValid() ||
        m_diffR == nullptr || m_diffG == nullptr || m_diffB == nullptr || m_diffA == nullptr ||
        m_ambientR == nullptr || m_ambientG == nullptr || m_ambientB == nullptr ||
        m_specularR == nullptr || m_specularG == nullptr || m_specularB == nullptr ||
        m_emissiveR == nullptr || m_emissiveG == nullptr || m_emissiveB == nullptr ||
        m_shininessSpin == nullptr || m_matWireCheck == nullptr || m_matLightCheck == nullptr ||
        m_matCullCheck == nullptr || m_matTransCheck == nullptr || m_matTextureEdit == nullptr ||
        m_matTexture2Edit == nullptr || m_matTexture3Edit == nullptr || m_matTexture4Edit == nullptr) {
        return;
    }
    const auto rec = m_sceneService->getEntity(m_selectedEntity);
    if (!rec) return;

    engine::MaterialParams mat = rec->material;
    mat.diffuseR = m_diffR->value();
    mat.diffuseG = m_diffG->value();
    mat.diffuseB = m_diffB->value();
    mat.diffuseA = m_diffA->value();
    mat.ambientR = m_ambientR->value();
    mat.ambientG = m_ambientG->value();
    mat.ambientB = m_ambientB->value();
    mat.specularR = m_specularR->value();
    mat.specularG = m_specularG->value();
    mat.specularB = m_specularB->value();
    mat.emissiveR = m_emissiveR->value();
    mat.emissiveG = m_emissiveG->value();
    mat.emissiveB = m_emissiveB->value();
    mat.shininess = static_cast<float>(m_shininessSpin->value());
    mat.wireframe = m_matWireCheck->isChecked();
    mat.lighting = m_matLightCheck->isChecked();
    mat.backfaceCulling = m_matCullCheck->isChecked();
    mat.transparent = m_matTransCheck->isChecked();
    mat.texturePath = m_matTextureEdit->text().trimmed().toStdString();
    mat.setTextureLayer(1, m_matTexture2Edit->text().trimmed().toStdString());
    mat.setTextureLayer(2, m_matTexture3Edit->text().trimmed().toStdString());
    mat.setTextureLayer(3, m_matTexture4Edit->text().trimmed().toStdString());

    m_sceneService->setEntityMaterial(m_selectedEntity, mat);
    // Material edits must survive crash recovery: the journal record is written
    // by MainWindow (which owns the project store).
    emit materialChanged(m_selectedEntity);
}

void InspectorDock::onBrowseTextureClicked() {
    QPointer<InspectorDock> self(this);
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Select Diffuse Texture"),
        QString(),
        QStringLiteral("Images (*.png *.jpg *.jpeg *.tga *.bmp)")
    );
    if (!self || path.isEmpty() || self->m_matTextureEdit == nullptr) return;
    self->m_matTextureEdit->setText(path);
    self->onMaterialParamChanged();
}

void InspectorDock::spawnPrimitive(engine::EntityKind kind) {
    if (m_sceneService == nullptr || m_undoStack == nullptr) return;

    core::LayerId targetLayer = m_creationLayerId.isValid()
        ? m_creationLayerId
        : m_sceneService->defaultLayerId();

    core::Transform tf;
    const float offset = static_cast<float>(m_sceneService->entityCount() % 6) * 1.5f;
    tf.position = {offset, 1.0f, 0.0f};

    QPointer<InspectorDock> self(this);
    m_undoStack->push(new CreateEntityCommand(
        m_sceneService, kind, {}, targetLayer, tf,
        [self]() {
            if (!self) return;
            emit self->sceneStructureChanged();
        },
        [self](core::EntityId id) {
            if (!self) return;
            self->setSelectedEntity(id);
            emit self->entitySelected(id);
        },
        m_projectDeltaSink
    ));
}

} // namespace irrcry::editor
