#include "editor/UndoCommands.h"

#include <QString>
#include <utility>

namespace irrcry::editor {
namespace {

[[nodiscard]] project::journal::EntitySnapshot toJournalSnapshot(const engine::SceneEntityRecord& record) {
    project::journal::EntitySnapshot snapshot;
    snapshot.entityId = record.id.value;
    snapshot.kind = static_cast<std::uint32_t>(record.kind);
    snapshot.name = record.name;
    snapshot.layerId = record.layerId.value;
    snapshot.parentId = record.parentId.value;
    snapshot.transform = record.transform;
    snapshot.visible = record.visible;
    snapshot.assetPath = record.assetPath;
    snapshot.groupName = record.groupName;
    snapshot.material = toJournalMaterial(record.material);
    return snapshot;
}

void appendDelta(const ProjectDeltaCallback& onDelta, project::journal::DeltaRecord record) {
    if (onDelta) (void)onDelta(record);
}

} // namespace

SetMaterialCommand::SetMaterialCommand(
    engine::IrrlichtSceneService* service,
    core::EntityId entityId,
    engine::MaterialParams oldMaterial,
    engine::MaterialParams newMaterial,
    EntityMutatedCallback onMutated,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(QStringLiteral("Set Material #%1").arg(entityId.value), parent)
    , m_service(service)
    , m_entityId(entityId)
    , m_oldMaterial(std::move(oldMaterial))
    , m_newMaterial(std::move(newMaterial))
    , m_onMutated(std::move(onMutated))
    , m_onDelta(std::move(onDelta)) {}

void SetMaterialCommand::undo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) (void)m_service->setEntityMaterial(m_entityId, m_oldMaterial);
    appendDelta(m_onDelta, project::journal::makeMaterialRecord(m_entityId.value, toJournalMaterial(m_oldMaterial)));
    if (m_onMutated) m_onMutated(m_entityId);
}

void SetMaterialCommand::redo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) (void)m_service->setEntityMaterial(m_entityId, m_newMaterial);
    appendDelta(m_onDelta, project::journal::makeMaterialRecord(m_entityId.value, toJournalMaterial(m_newMaterial)));
    if (m_onMutated) m_onMutated(m_entityId);
}

// -----------------------------------------------------------------------------
// SetTransformCommand
// -----------------------------------------------------------------------------
SetTransformCommand::SetTransformCommand(
    engine::IrrlichtSceneService* service,
    core::EntityId entityId,
    const core::Transform& oldTransform,
    const core::Transform& newTransform,
    EntityMutatedCallback onMutated,
    bool allowMerge,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(QStringLiteral("Transform Entity #%1").arg(entityId.value), parent)
    , m_service(service)
    , m_entityId(entityId)
    , m_oldTransform(oldTransform)
    , m_newTransform(newTransform)
    , m_onMutated(std::move(onMutated))
    , m_onDelta(std::move(onDelta))
    , m_allowMerge(allowMerge) {}

void SetTransformCommand::undo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityTransform(m_entityId, m_oldTransform);
    }
    appendDelta(m_onDelta, project::journal::makeTransformRecord(m_entityId.value, m_oldTransform));
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

void SetTransformCommand::redo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityTransform(m_entityId, m_newTransform);
    }
    appendDelta(m_onDelta, project::journal::makeTransformRecord(m_entityId.value, m_newTransform));
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

bool SetTransformCommand::mergeWith(const QUndoCommand* other) {
    if (!m_allowMerge || !m_entityId.isValid() || other == nullptr || other->id() != id()) {
        return false;
    }
    const auto* otherCmd = static_cast<const SetTransformCommand*>(other);
    if (otherCmd->m_entityId != m_entityId || !otherCmd->m_allowMerge) {
        return false;
    }
    m_newTransform = otherCmd->m_newTransform;
    return true;
}

// -----------------------------------------------------------------------------
// SetEntityNameCommand
// -----------------------------------------------------------------------------
SetEntityNameCommand::SetEntityNameCommand(
    engine::IrrlichtSceneService* service,
    core::EntityId entityId,
    std::string oldName,
    std::string newName,
    EntityMutatedCallback onMutated,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(QStringLiteral("Rename Entity #%1").arg(entityId.value), parent)
    , m_service(service)
    , m_entityId(entityId)
    , m_oldName(std::move(oldName))
    , m_newName(std::move(newName))
    , m_onMutated(std::move(onMutated))
    , m_onDelta(std::move(onDelta)) {}

void SetEntityNameCommand::undo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityName(m_entityId, m_oldName);
    }
    appendDelta(m_onDelta, project::journal::makeNameRecord(m_entityId.value, m_oldName));
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

void SetEntityNameCommand::redo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityName(m_entityId, m_newName);
    }
    appendDelta(m_onDelta, project::journal::makeNameRecord(m_entityId.value, m_newName));
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

// -----------------------------------------------------------------------------
// SetEntityVisibleCommand
// -----------------------------------------------------------------------------
SetEntityVisibleCommand::SetEntityVisibleCommand(
    engine::IrrlichtSceneService* service,
    core::EntityId entityId,
    bool oldVisible,
    bool newVisible,
    EntityMutatedCallback onMutated,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(QStringLiteral("Toggle Visibility #%1").arg(entityId.value), parent)
    , m_service(service)
    , m_entityId(entityId)
    , m_oldVisible(oldVisible)
    , m_newVisible(newVisible)
    , m_onMutated(std::move(onMutated))
    , m_onDelta(std::move(onDelta)) {}

void SetEntityVisibleCommand::undo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityVisible(m_entityId, m_oldVisible);
    }
    appendDelta(m_onDelta, project::journal::makeVisibleRecord(m_entityId.value, m_oldVisible));
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

void SetEntityVisibleCommand::redo() {
    if (!m_entityId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityVisible(m_entityId, m_newVisible);
    }
    appendDelta(m_onDelta, project::journal::makeVisibleRecord(m_entityId.value, m_newVisible));
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

// -----------------------------------------------------------------------------
// SetEntityLayerCommand
// -----------------------------------------------------------------------------
SetEntityLayerCommand::SetEntityLayerCommand(
    engine::IrrlichtSceneService* service,
    core::EntityId entityId,
    core::LayerId oldLayerId,
    core::LayerId newLayerId,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onMutated,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(QStringLiteral("Change Layer #%1").arg(entityId.value), parent)
    , m_service(service)
    , m_entityId(entityId)
    , m_oldLayerId(oldLayerId)
    , m_newLayerId(newLayerId)
    , m_onStructureChanged(std::move(onStructureChanged))
    , m_onMutated(std::move(onMutated))
    , m_onDelta(std::move(onDelta)) {}

void SetEntityLayerCommand::undo() {
    if (!m_entityId.isValid() || !m_oldLayerId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityLayer(m_entityId, m_oldLayerId);
    }
    appendDelta(m_onDelta, project::journal::makeLayerRecord(m_entityId.value, m_oldLayerId.value));
    if (m_onStructureChanged) {
        m_onStructureChanged();
    }
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

void SetEntityLayerCommand::redo() {
    if (!m_entityId.isValid() || !m_newLayerId.isValid()) return;
    if (m_service != nullptr) {
        m_service->setEntityLayer(m_entityId, m_newLayerId);
    }
    appendDelta(m_onDelta, project::journal::makeLayerRecord(m_entityId.value, m_newLayerId.value));
    if (m_onStructureChanged) {
        m_onStructureChanged();
    }
    if (m_onMutated) {
        m_onMutated(m_entityId);
    }
}

// -----------------------------------------------------------------------------
// CreateEntityCommand
// -----------------------------------------------------------------------------
CreateEntityCommand::CreateEntityCommand(
    engine::IrrlichtSceneService* service,
    engine::EntityKind kind,
    std::string name,
    core::LayerId layerId,
    const core::Transform& transform,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onSelectEntity,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(
          QStringLiteral("Create %1").arg(QString::fromStdString(engine::toString(kind))),
          parent
      )
    , m_service(service)
    , m_kind(kind)
    , m_name(std::move(name))
    , m_layerId(layerId)
    , m_transform(transform)
    , m_onStructureChanged(std::move(onStructureChanged))
    , m_onSelectEntity(std::move(onSelectEntity))
    , m_onDelta(std::move(onDelta)) {}

void CreateEntityCommand::journalCreation() {
    if (m_hasSnapshot && m_snapshot.id.isValid()) {
        appendDelta(m_onDelta, project::journal::makeEntityCreateRecord(toJournalSnapshot(m_snapshot)));
    }
}

void CreateEntityCommand::undo() {
    if (!m_hasSnapshot || !m_snapshot.id.isValid()) return;
    if (m_service != nullptr) {
        m_service->destroyEntity(m_snapshot.id);
    }
    appendDelta(m_onDelta, project::journal::makeEntityDeleteRecord(m_snapshot.id.value));
    if (m_onStructureChanged) {
        m_onStructureChanged();
    }
    if (m_onSelectEntity) {
        m_onSelectEntity({});
    }
}

void CreateEntityCommand::redo() {
    if (m_service == nullptr) {
        return;
    }

    if (!m_hasSnapshot) {
        const core::EntityId id = m_service->createEntity(
            m_kind,
            m_name,
            m_layerId,
            m_transform,
            true
        );
        if (!id.isValid()) {
            return;
        }
        if (auto rec = m_service->getEntity(id)) {
            m_snapshot = *rec;
            m_hasSnapshot = m_snapshot.id.isValid();
        }
    } else if (m_snapshot.id.isValid()) {
        m_service->restoreEntity(m_snapshot);
    }

    journalCreation();
    if (m_onStructureChanged) {
        m_onStructureChanged();
    }
    if (m_onSelectEntity && m_hasSnapshot && m_snapshot.id.isValid()) {
        m_onSelectEntity(m_snapshot.id);
    }
}

// -----------------------------------------------------------------------------
// DeleteEntityCommand
// -----------------------------------------------------------------------------
DeleteEntityCommand::DeleteEntityCommand(
    engine::IrrlichtSceneService* service,
    engine::SceneEntityRecord snapshot,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onSelectEntity,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(
          QStringLiteral("Delete %1").arg(QString::fromStdString(snapshot.name)),
          parent
      )
    , m_service(service)
    , m_snapshot(std::move(snapshot))
    , m_onStructureChanged(std::move(onStructureChanged))
    , m_onSelectEntity(std::move(onSelectEntity))
    , m_onDelta(std::move(onDelta)) {}

void DeleteEntityCommand::undo() {
    if (!m_snapshot.id.isValid()) return;
    if (m_service != nullptr) {
        m_service->restoreEntity(m_snapshot);
    }
    appendDelta(m_onDelta, project::journal::makeEntityCreateRecord(toJournalSnapshot(m_snapshot)));
    if (m_onStructureChanged) {
        m_onStructureChanged();
    }
    if (m_onSelectEntity) {
        m_onSelectEntity(m_snapshot.id);
    }
}

void DeleteEntityCommand::redo() {
    if (!m_snapshot.id.isValid()) return;
    if (m_service != nullptr) {
        m_service->destroyEntity(m_snapshot.id);
    }
    appendDelta(m_onDelta, project::journal::makeEntityDeleteRecord(m_snapshot.id.value));
    if (m_onStructureChanged) {
        m_onStructureChanged();
    }
    if (m_onSelectEntity) {
        m_onSelectEntity({});
    }
}

} // namespace irrcry::editor
