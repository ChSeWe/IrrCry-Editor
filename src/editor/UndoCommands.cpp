#include "editor/UndoCommands.h"

#include <QString>
#include <algorithm>
#include <exception>
#include <utility>
#include <unordered_set>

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
// Group and hierarchy commands
// -----------------------------------------------------------------------------
SetEntityGroupCommand::SetEntityGroupCommand(
    engine::IrrlichtSceneService* service, core::EntityId entityId,
    std::string oldGroup, std::string newGroup,
    EntityMutatedCallback onMutated, ProjectDeltaCallback onDelta, QUndoCommand* parent)
    : QUndoCommand(QStringLiteral("Set Entity Group #%1").arg(entityId.value), parent)
    , m_service(service), m_entityId(entityId), m_oldGroup(std::move(oldGroup)),
      m_newGroup(std::move(newGroup)), m_onMutated(std::move(onMutated)), m_onDelta(std::move(onDelta)) {}

bool SetEntityGroupCommand::apply(const std::string& value, const std::string& rollbackValue) {
    if (!m_service || !m_entityId.isValid() || !m_service->setEntityGroup(m_entityId, value)) {
        setObsolete(true); return false;
    }
    const auto record = m_service->getEntity(m_entityId);
    if (!record || (m_onDelta && !m_onDelta(project::journal::makeEntityBatchRecord(
            project::journal::PrefabBatchOperation::Create, {toJournalSnapshot(*record)})))) {
        (void)m_service->setEntityGroup(m_entityId, rollbackValue);
        setObsolete(true); return false;
    }
    if (m_onMutated) m_onMutated(m_entityId);
    return true;
}
void SetEntityGroupCommand::undo() { (void)apply(m_oldGroup, m_newGroup); }
void SetEntityGroupCommand::redo() { (void)apply(m_newGroup, m_oldGroup); }

SetEntityParentCommand::SetEntityParentCommand(
    engine::IrrlichtSceneService* service, core::EntityId entityId,
    core::EntityId oldParent, core::EntityId newParent,
    SceneStructureCallback onStructureChanged, EntityMutatedCallback onMutated,
    ProjectDeltaCallback onDelta, QUndoCommand* parent)
    : QUndoCommand(QStringLiteral("Attach Entity #%1").arg(entityId.value), parent)
    , m_service(service), m_entityId(entityId), m_oldParent(oldParent), m_newParent(newParent),
      m_onStructureChanged(std::move(onStructureChanged)), m_onMutated(std::move(onMutated)),
      m_onDelta(std::move(onDelta)) {}

bool SetEntityParentCommand::apply(core::EntityId value, core::EntityId rollbackValue) {
    if (!m_service || !m_entityId.isValid()) { setObsolete(true); return false; }
    const bool changed = value.isValid() ? m_service->setEntityParent(m_entityId, value)
                                         : m_service->clearEntityParent(m_entityId);
    if (!changed) { setObsolete(true); return false; }
    const auto record = m_service->getEntity(m_entityId);
    if (!record || (m_onDelta && !m_onDelta(project::journal::makeEntityBatchRecord(
            project::journal::PrefabBatchOperation::Create, {toJournalSnapshot(*record)})))) {
        if (rollbackValue.isValid()) (void)m_service->setEntityParent(m_entityId, rollbackValue);
        else (void)m_service->clearEntityParent(m_entityId);
        setObsolete(true); return false;
    }
    if (m_onStructureChanged) m_onStructureChanged();
    if (m_onMutated) m_onMutated(m_entityId);
    return true;
}
void SetEntityParentCommand::undo() { (void)apply(m_oldParent, m_newParent); }
void SetEntityParentCommand::redo() { (void)apply(m_newParent, m_oldParent); }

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
    : CreateEntityCommand(service, kind, std::move(name), layerId, transform,
                          std::move(onStructureChanged), std::move(onSelectEntity),
                          std::move(onDelta), {}, parent) {}

CreateEntityCommand::CreateEntityCommand(
    engine::IrrlichtSceneService* service,
    engine::EntityKind kind,
    std::string name,
    core::LayerId layerId,
    const core::Transform& transform,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onSelectEntity,
    ProjectDeltaCallback onDelta,
    std::string assetPath,
    QUndoCommand* parent
)
    : QUndoCommand(
          QStringLiteral("Create %1").arg(QString::fromStdString(engine::toString(kind))),
          parent
      )
    , m_service(service)
    , m_kind(kind)
    , m_name(std::move(name))
    , m_assetPath(std::move(assetPath))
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
            true,
            {},
            m_assetPath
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
InstantiatePrefabCommand::InstantiatePrefabCommand(
    engine::IrrlichtSceneService* service,
    std::string prefabLabel,
    InstantiateFactory factory,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onSelectEntity,
    ProjectDeltaCallback onDelta,
    ErrorCallback onError,
    QUndoCommand* parent)
    : QUndoCommand(QStringLiteral("Instantiate Prefab: %1").arg(QString::fromStdString(prefabLabel)), parent)
    , m_service(service)
    , m_prefabLabel(std::move(prefabLabel))
    , m_factory(std::move(factory))
    , m_onStructureChanged(std::move(onStructureChanged))
    , m_onSelectEntity(std::move(onSelectEntity))
    , m_onDelta(std::move(onDelta))
    , m_onError(std::move(onError)) {}

void InstantiatePrefabCommand::redo() {
    if (!m_service || !m_factory) { setObsolete(true); return; }
    std::string error;
    std::vector<core::EntityId> created;
    try { created = m_factory(&error); }
    catch (const std::exception& exception) { error = exception.what(); }
    catch (...) { error = "unknown exception while instantiating prefab"; }
    // The factory contract is all-or-nothing. A non-empty diagnostic means a
    // partial result is not a successful instantiation and must be rolled back.
    if (!error.empty()) {
        for (auto it = created.rbegin(); it != created.rend(); ++it)
            if (m_service->getEntity(*it)) (void)m_service->destroyEntity(*it);
        if (m_onError) m_onError(error);
        if (!m_everCreated) setObsolete(true);
        return;
    }
    if (created.empty()) {
        error = "prefab factory did not create any entities: " + m_prefabLabel;
        if (m_onError) m_onError(error);
        if (!m_everCreated) setObsolete(true);
        return;
    }
    // Reject partial/invalid factory results and roll back all returned entities.
    bool valid = true;
    for (std::size_t i = 0; i < created.size(); ++i) {
        if (!created[i].isValid() || std::find(created.begin(), created.begin() + static_cast<std::ptrdiff_t>(i), created[i]) !=
                                      created.begin() + static_cast<std::ptrdiff_t>(i) || !m_service->getEntity(created[i])) {
            valid = false;
            error = "prefab factory returned an invalid, duplicate, or non-existent entity id";
            break;
        }
    }
    if (!valid) {
        for (auto it = created.rbegin(); it != created.rend(); ++it) (void)m_service->destroyEntity(*it);
        if (m_onError) m_onError(error);
        if (!m_everCreated) setObsolete(true);
        return;
    }
    std::vector<project::journal::EntitySnapshot> snapshots;
    snapshots.reserve(created.size());
    for (const auto id : created) {
        const auto snapshot = m_service->getEntity(id);
        if (!snapshot) {
            for (auto it = created.rbegin(); it != created.rend(); ++it) (void)m_service->destroyEntity(*it);
            if (m_onError) m_onError("prefab changed before its complete entity snapshot could be journaled");
            setObsolete(true);
            return;
        }
        snapshots.push_back(toJournalSnapshot(*snapshot));
    }
    if (m_onDelta && !m_onDelta(project::journal::makePrefabBatchRecord(
            project::journal::PrefabBatchOperation::Create, snapshots))) {
        for (auto it = created.rbegin(); it != created.rend(); ++it) (void)m_service->destroyEntity(*it);
        if (m_onError) m_onError("prefab was rolled back because its atomic project-journal record could not be written");
        setObsolete(true);
        return;
    }
    m_createdIds = std::move(created);
    m_everCreated = true;
    if (m_onStructureChanged) m_onStructureChanged();
    if (m_onSelectEntity && !m_createdIds.empty()) m_onSelectEntity(m_createdIds.front());
}

void InstantiatePrefabCommand::undo() {
    if (!m_service || m_createdIds.empty()) return;
    std::vector<project::journal::EntitySnapshot> snapshots;
    snapshots.reserve(m_createdIds.size());
    for (const auto id : m_createdIds) {
        const auto snapshot = m_service->getEntity(id);
        if (!snapshot) {
            if (m_onError) m_onError("cannot atomically undo prefab: one or more instantiated entities no longer exist");
            setObsolete(true);
            return;
        }
        snapshots.push_back(toJournalSnapshot(*snapshot));
    }
    // A single CRC-framed record makes the whole prefab delete visible to
    // recovery or not visible at all. Never emit one journal frame per child.
    if (m_onDelta && !m_onDelta(project::journal::makePrefabBatchRecord(
            project::journal::PrefabBatchOperation::Delete, snapshots))) {
        if (m_onError) m_onError("prefab undo was cancelled because its atomic project-journal record could not be written");
        setObsolete(true);
        return;
    }
    // Destruction is reverse topological order (children before parents).
    for (auto it = m_createdIds.rbegin(); it != m_createdIds.rend(); ++it) {
        if (!m_service->destroyEntity(*it)) {
            // Avoid leaving a partially deleted prefab in the live scene. Clear
            // any surviving original entities and invoke the same transactional
            // factory used by redo to rebuild the complete prefab.
            for (auto cleanup = m_createdIds.rbegin(); cleanup != m_createdIds.rend(); ++cleanup)
                if (m_service->getEntity(*cleanup)) (void)m_service->destroyEntity(*cleanup);
            std::string rebuildError;
            auto rebuilt = m_factory(&rebuildError);
            bool rebuildValid = rebuildError.empty() && !rebuilt.empty();
            for (std::size_t index = 0; rebuildValid && index < rebuilt.size(); ++index) {
                if (!rebuilt[index].isValid() ||
                    std::find(rebuilt.begin(), rebuilt.begin() + static_cast<std::ptrdiff_t>(index), rebuilt[index]) !=
                        rebuilt.begin() + static_cast<std::ptrdiff_t>(index) ||
                    !m_service->getEntity(rebuilt[index])) {
                    rebuildValid = false;
                    rebuildError = "prefab rollback factory returned an invalid, duplicate, or missing entity";
                }
            }
            std::vector<project::journal::EntitySnapshot> rebuiltSnapshots;
            if (rebuildValid) {
                rebuiltSnapshots.reserve(rebuilt.size());
                for (const auto newId : rebuilt) {
                    const auto snapshot = m_service->getEntity(newId);
                    if (!snapshot) {
                        rebuildValid = false;
                        rebuildError = "prefab rollback entity disappeared before snapshotting";
                        break;
                    }
                    rebuiltSnapshots.push_back(toJournalSnapshot(*snapshot));
                }
            }
            if (rebuildValid && m_onDelta &&
                !m_onDelta(project::journal::makePrefabBatchRecord(
                    project::journal::PrefabBatchOperation::Create, rebuiltSnapshots))) {
                rebuildValid = false;
                rebuildError = "could not journal the restored prefab as one atomic batch";
            }
            if (rebuildValid) {
                m_createdIds = std::move(rebuilt);
            } else {
                for (auto cleanup = rebuilt.rbegin(); cleanup != rebuilt.rend(); ++cleanup)
                    if (m_service->getEntity(*cleanup)) (void)m_service->destroyEntity(*cleanup);
                m_createdIds.clear();
                if (m_onError) m_onError("prefab undo failed and rollback could not rebuild the prefab: " + rebuildError);
                setObsolete(true);
            }
            if (m_onError) m_onError("prefab deletion failed; the command attempted to restore the complete prefab");
            if (m_onStructureChanged) m_onStructureChanged();
            return;
        }
    }
    m_createdIds.clear();
    if (m_onStructureChanged) m_onStructureChanged();
    if (m_onSelectEntity) m_onSelectEntity(core::EntityId{});
}

DeleteEntityCommand::DeleteEntityCommand(
    engine::IrrlichtSceneService* service,
    engine::SceneEntityRecord snapshot,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onSelectEntity,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : DeleteEntityCommand(
          service,
          std::vector<core::EntityId>{snapshot.id},
          std::move(onStructureChanged),
          std::move(onSelectEntity),
          std::move(onDelta),
          parent) {
    if (m_service == nullptr && m_subtreeSnapshots.empty() && snapshot.id.isValid()) {
        m_snapshot = snapshot;
        m_subtreeSnapshots.push_back(std::move(snapshot));
    }
}

DeleteEntityCommand::DeleteEntityCommand(
    engine::IrrlichtSceneService* service,
    std::vector<core::EntityId> rootEntityIds,
    SceneStructureCallback onStructureChanged,
    EntityMutatedCallback onSelectEntity,
    ProjectDeltaCallback onDelta,
    QUndoCommand* parent
)
    : QUndoCommand(QStringLiteral("Delete %1 entit%2")
          .arg(static_cast<qulonglong>(rootEntityIds.size()))
          .arg(rootEntityIds.size() == 1 ? QStringLiteral("y") : QStringLiteral("ies")), parent)
    , m_service(service)
    , m_onStructureChanged(std::move(onStructureChanged))
    , m_onSelectEntity(std::move(onSelectEntity))
    , m_onDelta(std::move(onDelta)) {
    if (m_service == nullptr) {
        setObsolete(true);
        return;
    }

    // Normalize roots: remove invalid/duplicate selections and any selected entity
    // whose ancestor is also selected. This avoids two commands deleting the same tree.
    std::unordered_set<std::uint64_t> selected;
    for (const auto id : rootEntityIds) {
        if (id.isValid() && m_service->getEntity(id)) selected.insert(id.value);
    }
    for (const auto id : rootEntityIds) {
        if (!id.isValid() || !selected.contains(id.value) ||
            std::find(m_rootIds.begin(), m_rootIds.end(), id) != m_rootIds.end()) continue;
        bool coveredBySelectedAncestor = false;
        auto parentId = m_service->getEntityParent(id);
        std::unordered_set<std::uint64_t> ancestry;
        while (parentId && parentId->isValid() && ancestry.insert(parentId->value).second) {
            if (selected.contains(parentId->value)) {
                coveredBySelectedAncestor = true;
                break;
            }
            parentId = m_service->getEntityParent(*parentId);
        }
        if (!coveredBySelectedAncestor) m_rootIds.push_back(id);
    }

    if (m_rootIds.empty()) {
        setObsolete(true);
        return;
    }

    std::unordered_set<std::uint64_t> visited;
    const auto collect = [&](const auto& self, core::EntityId id) -> void {
        if (!id.isValid() || !visited.insert(id.value).second) return;
        const auto record = m_service->getEntity(id);
        if (!record) return;
        m_subtreeSnapshots.push_back(*record);
        for (const auto childId : m_service->getEntityChildren(id)) self(self, childId);
    };
    for (const auto rootId : m_rootIds) collect(collect, rootId);

    if (m_subtreeSnapshots.empty()) {
        setObsolete(true);
        return;
    }
    m_snapshot = m_subtreeSnapshots.front();
    setText(m_rootIds.size() == 1
        ? QStringLiteral("Delete %1").arg(QString::fromStdString(m_snapshot.name))
        : QStringLiteral("Delete %1 entities").arg(static_cast<qulonglong>(m_subtreeSnapshots.size())));
}

void DeleteEntityCommand::undo() {
    if (m_service == nullptr || m_subtreeSnapshots.empty()) {
        setObsolete(true);
        return;
    }

    std::vector<core::EntityId> restored;
    restored.reserve(m_subtreeSnapshots.size());
    for (const auto& record : m_subtreeSnapshots) {
        // Never overwrite entities that appeared after this command was applied.
        if (m_service->getEntity(record.id) || !m_service->restoreEntity(record)) {
            for (auto it = restored.rbegin(); it != restored.rend(); ++it)
                (void)m_service->destroyEntity(*it);
            setObsolete(true);
            return;
        }
        restored.push_back(record.id);
    }

    std::vector<project::journal::EntitySnapshot> journalSnapshots;
    journalSnapshots.reserve(m_subtreeSnapshots.size());
    for (const auto& record : m_subtreeSnapshots)
        journalSnapshots.push_back(toJournalSnapshot(record));

    if (m_onDelta && !m_onDelta(project::journal::makeEntityBatchRecord(
            project::journal::PrefabBatchOperation::Create, journalSnapshots))) {
        for (auto it = restored.rbegin(); it != restored.rend(); ++it)
            (void)m_service->destroyEntity(*it);
        setObsolete(true);
        return;
    }

    if (m_onStructureChanged) m_onStructureChanged();
    if (m_onSelectEntity) m_onSelectEntity(m_snapshot.id);
}

void DeleteEntityCommand::redo() {
    if (m_service == nullptr || m_rootIds.empty() || m_subtreeSnapshots.empty()) {
        setObsolete(true);
        return;
    }
    for (const auto rootId : m_rootIds) {
        if (!m_service->getEntity(rootId)) {
            setObsolete(true);
            return;
        }
    }

    for (const auto rootId : m_rootIds) {
        if (!m_service->destroyEntity(rootId)) {
            // Restore every missing record in parent-first order. Existing records
            // belong to roots which have not yet been deleted and must be preserved.
            std::vector<core::EntityId> restored;
            for (const auto& record : m_subtreeSnapshots) {
                if (m_service->getEntity(record.id)) continue;
                if (!m_service->restoreEntity(record)) break;
                restored.push_back(record.id);
            }
            bool complete = true;
            for (const auto& record : m_subtreeSnapshots)
                if (!m_service->getEntity(record.id)) { complete = false; break; }
            if (!complete) {
                for (auto it = restored.rbegin(); it != restored.rend(); ++it)
                    (void)m_service->destroyEntity(*it);
            }
            setObsolete(true);
            return;
        }
    }

    std::vector<project::journal::EntitySnapshot> journalSnapshots;
    journalSnapshots.reserve(m_subtreeSnapshots.size());
    for (const auto& record : m_subtreeSnapshots)
        journalSnapshots.push_back(toJournalSnapshot(record));

    if (m_onDelta && !m_onDelta(project::journal::makeEntityBatchRecord(
            project::journal::PrefabBatchOperation::Delete, journalSnapshots))) {
        std::vector<core::EntityId> restored;
        for (const auto& record : m_subtreeSnapshots) {
            if (m_service->getEntity(record.id)) continue;
            if (!m_service->restoreEntity(record)) break;
            restored.push_back(record.id);
        }
        bool complete = true;
        for (const auto& record : m_subtreeSnapshots)
            if (!m_service->getEntity(record.id)) { complete = false; break; }
        if (!complete) {
            for (auto it = restored.rbegin(); it != restored.rend(); ++it)
                (void)m_service->destroyEntity(*it);
        }
        setObsolete(true);
        return;
    }

    if (m_onStructureChanged) m_onStructureChanged();
    if (m_onSelectEntity) m_onSelectEntity({});
}

} // namespace irrcry::editor
