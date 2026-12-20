#include "editor/OutlinerDock.h"
#include "editor/UndoCommands.h"

#include <QAbstractItemView>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

namespace irrcry::editor {

namespace {
constexpr int kRoleItemId   = Qt::UserRole;
constexpr int kRoleIsLayer  = Qt::UserRole + 1;
} // namespace

OutlinerDock::OutlinerDock(
    engine::IrrlichtSceneService* sceneService,
    QUndoStack* undoStack,
    QWidget* parent
)
    : QWidget(parent)
    , m_sceneService(sceneService)
    , m_undoStack(undoStack) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    auto* topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(4);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText(QStringLiteral("Filter entities & layers..."));
    m_filterEdit->setClearButtonEnabled(true);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &OutlinerDock::onFilterTextChanged);

    m_addLayerButton = new QPushButton(QStringLiteral("+ Layer"), this);
    m_addLayerButton->setToolTip(QStringLiteral("Create a new scene layer"));
    connect(m_addLayerButton, &QPushButton::clicked, this, &OutlinerDock::onAddLayerClicked);

    topRow->addWidget(m_filterEdit, 1);
    topRow->addWidget(m_addLayerButton);
    layout->addLayout(topRow);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Type"), QStringLiteral("ID")});
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &OutlinerDock::onItemSelectionChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &OutlinerDock::onItemChanged);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &OutlinerDock::onContextMenuRequested);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (item != nullptr && !item->data(0, kRoleIsLayer).toBool()) {
            const core::EntityId id{item->data(0, kRoleItemId).toULongLong()};
            if (id.isValid()) {
                emit focusEntityRequested(id);
            }
        }
    });

    layout->addWidget(m_tree, 1);
}

void OutlinerDock::rebuildTree() {
    if (m_sceneService == nullptr || m_tree == nullptr) {
        return;
    }

    m_isRebuilding = true;
    QSignalBlocker blocker(m_tree);
    m_tree->clear();

    const auto layers = m_sceneService->layers();
    if (!m_activeLayer.isValid()) {
        m_activeLayer = m_sceneService->defaultLayerId();
    }

    QTreeWidgetItem* itemToSelect = nullptr;

    for (const auto& layer : layers) {
        auto* layerItem = new QTreeWidgetItem(m_tree);
        layerItem->setText(0, QString::fromStdString(layer.name));
        layerItem->setText(1, layer.frozen ? QStringLiteral("Layer [Frozen]") : QStringLiteral("Layer"));
        layerItem->setText(2, QStringLiteral("L%1").arg(layer.id.value));
        layerItem->setData(0, kRoleItemId, static_cast<qulonglong>(layer.id.value));
        layerItem->setData(0, kRoleIsLayer, true);
        layerItem->setFlags(layerItem->flags() | Qt::ItemIsUserCheckable);
        layerItem->setCheckState(0, layer.visible ? Qt::Checked : Qt::Unchecked);

        const auto entities = m_sceneService->entitiesInLayer(layer.id);
        for (const auto& ent : entities) {
            auto* entItem = new QTreeWidgetItem(layerItem);
            QString label = QString::fromStdString(ent.name);
            if (!ent.groupName.empty()) {
                label += QStringLiteral("  [%1]").arg(QString::fromStdString(ent.groupName));
            }
            entItem->setText(0, label);
            entItem->setText(1, QString::fromStdString(engine::toString(ent.kind)));
            entItem->setText(2, QStringLiteral("#%1").arg(ent.id.value));
            entItem->setData(0, kRoleItemId, static_cast<qulonglong>(ent.id.value));
            entItem->setData(0, kRoleIsLayer, false);
            entItem->setFlags(entItem->flags() | Qt::ItemIsUserCheckable);
            entItem->setCheckState(0, ent.visible ? Qt::Checked : Qt::Unchecked);

            if (ent.id == m_selectedEntity) {
                itemToSelect = entItem;
            }
        }

        layerItem->setExpanded(true);
    }

    if (itemToSelect != nullptr) {
        m_tree->setCurrentItem(itemToSelect);
        itemToSelect->setSelected(true);
    }

    m_isRebuilding = false;
    applyFilter();
}

void OutlinerDock::setSelectedEntity(core::EntityId entityId) {
    m_selectedEntity = entityId;
    if (m_tree == nullptr) {
        return;
    }

    QSignalBlocker blocker(m_tree);
    m_tree->clearSelection();

    if (!entityId.isValid()) {
        return;
    }

    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* layerItem = m_tree->topLevelItem(i);
        if (layerItem == nullptr) continue;
        for (int j = 0; j < layerItem->childCount(); ++j) {
            QTreeWidgetItem* entItem = layerItem->child(j);
            if (entItem == nullptr || entItem->data(0, kRoleIsLayer).toBool()) continue;
            if (entItem->data(0, kRoleItemId).toULongLong() == entityId.value) {
                m_tree->setCurrentItem(entItem);
                entItem->setSelected(true);
                m_tree->scrollToItem(entItem);
                return;
            }
        }
    }
}

void OutlinerDock::onFilterTextChanged(const QString& /*text*/) {
    applyFilter();
}

void OutlinerDock::applyFilter() {
    if (m_tree == nullptr || m_filterEdit == nullptr) {
        return;
    }

    const QString query = m_filterEdit->text().trimmed();
    const bool hasQuery = !query.isEmpty();

    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* layerItem = m_tree->topLevelItem(i);
        if (layerItem == nullptr) continue;
        const bool layerMatches = !hasQuery ||
            layerItem->text(0).contains(query, Qt::CaseInsensitive);

        bool anyChildVisible = false;
        for (int j = 0; j < layerItem->childCount(); ++j) {
            QTreeWidgetItem* child = layerItem->child(j);
            if (child == nullptr) continue;
            const bool childMatches = !hasQuery ||
                layerMatches ||
                child->text(0).contains(query, Qt::CaseInsensitive) ||
                child->text(1).contains(query, Qt::CaseInsensitive);
            child->setHidden(!childMatches);
            if (childMatches) {
                anyChildVisible = true;
            }
        }

        layerItem->setHidden(hasQuery && !layerMatches && !anyChildVisible);
        if (hasQuery && anyChildVisible) {
            layerItem->setExpanded(true);
        }
    }
}

void OutlinerDock::onItemSelectionChanged() {
    if (m_isRebuilding || m_tree == nullptr) {
        return;
    }

    const auto selected = m_tree->selectedItems();
    if (selected.isEmpty()) {
        m_selectedEntity = {};
        emit entitySelected({});
        return;
    }

    QTreeWidgetItem* item = selected.first();
    if (item == nullptr) {
        m_selectedEntity = {};
        emit entitySelected({});
        return;
    }
    const bool isLayer = item->data(0, kRoleIsLayer).toBool();
    const qulonglong rawId = item->data(0, kRoleItemId).toULongLong();

    if (isLayer) {
        m_activeLayer = core::LayerId{rawId};
        m_selectedEntity = {};
        emit entitySelected({});
        return;
    }

    m_selectedEntity = core::EntityId{rawId};
    if (!m_selectedEntity.isValid()) {
        emit entitySelected({});
        return;
    }
    if (m_sceneService != nullptr) {
        if (auto rec = m_sceneService->getEntity(m_selectedEntity)) {
            m_activeLayer = rec->layerId;
        }
    }
    emit entitySelected(m_selectedEntity);
}

void OutlinerDock::onItemChanged(QTreeWidgetItem* item, int column) {
    if (m_isRebuilding || item == nullptr || column != 0 || m_sceneService == nullptr) {
        return;
    }

    const bool checked = (item->checkState(0) == Qt::Checked);
    const bool isLayer = item->data(0, kRoleIsLayer).toBool();
    const qulonglong rawId = item->data(0, kRoleItemId).toULongLong();

    if (isLayer) {
        const core::LayerId layerId{rawId};
        if (!layerId.isValid()) return;
        m_sceneService->setLayerVisible(layerId, checked);
        emit sceneStructureChanged();
        return;
    }

    const core::EntityId entityId{rawId};
    if (!entityId.isValid()) return;
    auto rec = m_sceneService->getEntity(entityId);
    if (!rec || rec->visible == checked) {
        return;
    }

    if (m_undoStack != nullptr) {
        QPointer<OutlinerDock> self(this);
        m_undoStack->push(new SetEntityVisibleCommand(
            m_sceneService,
            entityId,
            rec->visible,
            checked,
            [self](core::EntityId id) {
                if (!self) return;
                self->rebuildTree();
                emit self->entityMutated(id);
            },
            m_projectDeltaSink
        ));
    } else {
        m_sceneService->setEntityVisible(entityId, checked);
        emit entityMutated(entityId);
    }
}

void OutlinerDock::onContextMenuRequested(const QPoint& pos) {
    if (m_sceneService == nullptr || m_tree == nullptr) {
        return;
    }

    QTreeWidgetItem* clickedItem = m_tree->itemAt(pos);
    core::LayerId targetLayer = m_activeLayer.isValid()
        ? m_activeLayer
        : m_sceneService->defaultLayerId();
    core::EntityId clickedEntity;

    if (clickedItem != nullptr) {
        const bool isLayer = clickedItem->data(0, kRoleIsLayer).toBool();
        const qulonglong rawId = clickedItem->data(0, kRoleItemId).toULongLong();
        if (isLayer) {
            targetLayer = core::LayerId{rawId};
        } else {
            clickedEntity = core::EntityId{rawId};
            if (auto rec = m_sceneService->getEntity(clickedEntity)) {
                targetLayer = rec->layerId;
            }
        }
    }

    QMenu menu(this);
    auto* createMenu = menu.addMenu(QStringLiteral("Create Entity"));
    createMenu->addAction(QStringLiteral("Cube"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::Cube, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Sphere"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::Sphere, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Cylinder"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::Cylinder, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Plane"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::Plane, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Water Volume"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::WaterVolume, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Particle Emitter"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::ParticleEmitter, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Decal"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::Decal, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Point Light"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::PointLight, targetLayer);
    });
    createMenu->addAction(QStringLiteral("Empty Entity"), this, [this, targetLayer]() {
        spawnEntityViaUndo(engine::EntityKind::Empty, targetLayer);
    });

    QWidget* vp = m_tree->viewport();
    if (vp == nullptr) {
        return;
    }

    auto* prefabMenu = menu.addMenu(QStringLiteral("Groups & Prefabs"));
    QPointer<OutlinerDock> self(this);
    if (clickedEntity.isValid()) {
        prefabMenu->addAction(QStringLiteral("Assign Group Name..."), this, [self, clickedEntity]() {
            if (!self) return;
            bool ok = false;
            const QString grp = QInputDialog::getText(
                self, QStringLiteral("Assign Group"), QStringLiteral("Group name:"),
                QLineEdit::Normal, QStringLiteral("PropGroup_01"), &ok
            ).trimmed();
            if (!self || !ok || self->m_sceneService == nullptr) return;
            self->m_sceneService->setEntityGroup(clickedEntity, grp.toStdString());
            self->rebuildTree();
        });
        prefabMenu->addAction(QStringLiteral("Save as Prefab (.prefab)..."), this, [self, clickedEntity]() {
            if (!self) return;
            const QString path = QFileDialog::getSaveFileName(
                self, QStringLiteral("Save Prefab XML"), QString(), QStringLiteral("CryPrefab (*.prefab)")
            );
            if (!self || path.isEmpty() || self->m_sceneService == nullptr) return;
            std::vector<core::EntityId> ids{clickedEntity};
            if (auto rec = self->m_sceneService->getEntity(clickedEntity); rec && !rec->groupName.empty()) {
                ids.clear();
                for (const auto& e : self->m_sceneService->entities()) {
                    if (e.groupName == rec->groupName) ids.push_back(e.id);
                }
            }
            std::string err;
            if (!self->m_sceneService->savePrefabToFile(ids, path.toUtf8().toStdString(), &err)) {
                if (self) {
                    QMessageBox::warning(self, QStringLiteral("Prefab Save Failed"), QString::fromStdString(err));
                }
            }
        });
    }
    prefabMenu->addAction(QStringLiteral("Instantiate Prefab (.prefab)..."), this, [self]() {
        if (!self) return;
        const QString path = QFileDialog::getOpenFileName(
            self, QStringLiteral("Load Prefab XML"), QString(), QStringLiteral("CryPrefab (*.prefab)")
        );
        if (!self || path.isEmpty() || self->m_sceneService == nullptr) return;
        std::string err;
        const auto spawned = self->m_sceneService->instantiatePrefabFromFile(path.toUtf8().toStdString(), {2.0f, 0.0f, 2.0f}, &err);
        if (spawned.empty() && !err.empty()) {
            if (self) {
                QMessageBox::warning(self, QStringLiteral("Prefab Load Failed"), QString::fromStdString(err));
            }
        } else if (self) {
            self->rebuildTree();
            emit self->sceneStructureChanged();
        }
    });

    if (clickedEntity.isValid()) {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Focus Camera (F)"), this, [self, clickedEntity]() {
            if (!self) return;
            emit self->focusEntityRequested(clickedEntity);
        });
        menu.addAction(QStringLiteral("Delete Entity"), this, [self, clickedEntity]() {
            if (!self) return;
            self->deleteEntityViaUndo(clickedEntity);
        });
    }

    menu.exec(vp->mapToGlobal(pos));
}

void OutlinerDock::onAddLayerClicked() {
    if (m_sceneService == nullptr) {
        return;
    }

    QPointer<OutlinerDock> self(this);
    bool ok = false;
    const QString name = QInputDialog::getText(
        this,
        QStringLiteral("New Layer"),
        QStringLiteral("Layer name:"),
        QLineEdit::Normal,
        QStringLiteral("Gameplay"),
        &ok
    ).trimmed();

    if (!self || !ok || name.isEmpty() || self->m_sceneService == nullptr) {
        return;
    }

    self->m_activeLayer = self->m_sceneService->createLayer(name.toStdString());
    self->rebuildTree();
    emit self->sceneStructureChanged();
}

void OutlinerDock::spawnEntityViaUndo(engine::EntityKind kind, core::LayerId targetLayer) {
    if (m_sceneService == nullptr || m_undoStack == nullptr) {
        return;
    }

    core::Transform tf;
    tf.position = {0.0f, 1.0f, 0.0f};

    QPointer<OutlinerDock> self(this);
    m_undoStack->push(new CreateEntityCommand(
        m_sceneService,
        kind,
        {},
        targetLayer,
        tf,
        [self]() {
            if (!self) return;
            self->rebuildTree();
            emit self->sceneStructureChanged();
        },
        [self](core::EntityId newId) {
            if (!self) return;
            self->setSelectedEntity(newId);
            emit self->entitySelected(newId);
        },
        m_projectDeltaSink
    ));
}

void OutlinerDock::deleteEntityViaUndo(core::EntityId entityId) {
    if (m_sceneService == nullptr || m_undoStack == nullptr || !entityId.isValid()) {
        return;
    }

    auto rec = m_sceneService->getEntity(entityId);
    if (!rec) {
        return;
    }

    QPointer<OutlinerDock> self(this);
    m_undoStack->push(new DeleteEntityCommand(
        m_sceneService,
        *rec,
        [self]() {
            if (!self) return;
            self->rebuildTree();
            emit self->sceneStructureChanged();
        },
        [self](core::EntityId restoredId) {
            if (!self) return;
            self->setSelectedEntity(restoredId);
            emit self->entitySelected(restoredId);
        },
        m_projectDeltaSink
    ));
}

} // namespace irrcry::editor
