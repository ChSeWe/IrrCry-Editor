#pragma once

#include "core/Types.h"
#include "engine/IrrlichtSceneService.h"
#include "project/journal/DeltaPayload.h"

#include <QUndoCommand>

#include <functional>
#include <string>

namespace irrcry::editor {

using EntityMutatedCallback = std::function<void(core::EntityId)>;
using SceneStructureCallback = std::function<void()>;

/**
 * Rev. 10 project delta journaling: every undoable editor operation forwards its
 * serialized new/old state here. The MainWindow wires this to ProjectStore::appendDelta;
 * a null sink (no .eproj open) makes journaling a no-op.
 */
using ProjectDeltaCallback = std::function<bool(project::journal::DeltaRecord)>;

class SetTransformCommand final : public QUndoCommand {
public:
    SetTransformCommand(
        engine::IrrlichtSceneService* service,
        core::EntityId entityId,
        const core::Transform& oldTransform,
        const core::Transform& newTransform,
        EntityMutatedCallback onMutated,
        bool allowMerge = true,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;
    [[nodiscard]] int id() const override { return 1001; }
    bool mergeWith(const QUndoCommand* other) override;

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    core::EntityId m_entityId;
    core::Transform m_oldTransform;
    core::Transform m_newTransform;
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
    bool m_allowMerge{true};
};

/**
 * Rev. 12 conversion helpers between the engine material parameters and the
 * journal-level material snapshot (the journal layer stays engine-free).
 */
[[nodiscard]] inline project::journal::JournalMaterial toJournalMaterial(const engine::MaterialParams& params) {
    project::journal::JournalMaterial material;
    material.diffuseR = params.diffuseR; material.diffuseG = params.diffuseG;
    material.diffuseB = params.diffuseB; material.diffuseA = params.diffuseA;
    material.ambientR = params.ambientR; material.ambientG = params.ambientG; material.ambientB = params.ambientB;
    material.specularR = params.specularR; material.specularG = params.specularG; material.specularB = params.specularB;
    material.emissiveR = params.emissiveR; material.emissiveG = params.emissiveG; material.emissiveB = params.emissiveB;
    material.shininess = params.shininess;
    material.wireframe = params.wireframe;
    material.lighting = params.lighting;
    material.backfaceCulling = params.backfaceCulling;
    material.transparent = params.transparent;
    for (int layer = 0; layer < 4; ++layer) material.textures[layer] = params.textureLayer(layer);
    return material;
}

[[nodiscard]] inline engine::MaterialParams fromJournalMaterial(const project::journal::JournalMaterial& material) {
    engine::MaterialParams params;
    params.diffuseR = material.diffuseR; params.diffuseG = material.diffuseG;
    params.diffuseB = material.diffuseB; params.diffuseA = material.diffuseA;
    params.ambientR = material.ambientR; params.ambientG = material.ambientG; params.ambientB = material.ambientB;
    params.specularR = material.specularR; params.specularG = material.specularG; params.specularB = material.specularB;
    params.emissiveR = material.emissiveR; params.emissiveG = material.emissiveG; params.emissiveB = material.emissiveB;
    params.shininess = material.shininess;
    params.wireframe = material.wireframe;
    params.lighting = material.lighting;
    params.backfaceCulling = material.backfaceCulling;
    params.transparent = material.transparent;
    for (int layer = 0; layer < 4; ++layer) params.setTextureLayer(layer, material.textures[layer]);
    return params;
}

/** Assigns a full material (all texture layers, colors, flags); undoable + journaled. */
class SetMaterialCommand final : public QUndoCommand {
public:
    SetMaterialCommand(
        engine::IrrlichtSceneService* service,
        core::EntityId entityId,
        engine::MaterialParams oldMaterial,
        engine::MaterialParams newMaterial,
        EntityMutatedCallback onMutated,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    core::EntityId m_entityId;
    engine::MaterialParams m_oldMaterial;
    engine::MaterialParams m_newMaterial;
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
};

class SetEntityNameCommand final : public QUndoCommand {
public:
    SetEntityNameCommand(
        engine::IrrlichtSceneService* service,
        core::EntityId entityId,
        std::string oldName,
        std::string newName,
        EntityMutatedCallback onMutated,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    core::EntityId m_entityId;
    std::string m_oldName;
    std::string m_newName;
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
};

class SetEntityGroupCommand final : public QUndoCommand {
public:
    SetEntityGroupCommand(engine::IrrlichtSceneService* service, core::EntityId entityId,
                          std::string oldGroup, std::string newGroup,
                          EntityMutatedCallback onMutated, ProjectDeltaCallback onDelta = nullptr,
                          QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;
private:
    bool apply(const std::string& value, const std::string& rollbackValue);
    engine::IrrlichtSceneService* m_service{};
    core::EntityId m_entityId;
    std::string m_oldGroup;
    std::string m_newGroup;
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
};

class SetEntityParentCommand final : public QUndoCommand {
public:
    SetEntityParentCommand(engine::IrrlichtSceneService* service, core::EntityId entityId,
                           core::EntityId oldParent, core::EntityId newParent,
                           SceneStructureCallback onStructureChanged,
                           EntityMutatedCallback onMutated, ProjectDeltaCallback onDelta = nullptr,
                           QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;
private:
    bool apply(core::EntityId value, core::EntityId rollbackValue);
    engine::IrrlichtSceneService* m_service{};
    core::EntityId m_entityId;
    core::EntityId m_oldParent;
    core::EntityId m_newParent;
    SceneStructureCallback m_onStructureChanged;
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
};

class SetEntityVisibleCommand final : public QUndoCommand {
public:
    SetEntityVisibleCommand(
        engine::IrrlichtSceneService* service,
        core::EntityId entityId,
        bool oldVisible,
        bool newVisible,
        EntityMutatedCallback onMutated,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    core::EntityId m_entityId;
    bool m_oldVisible{true};
    bool m_newVisible{true};
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
};

class SetEntityLayerCommand final : public QUndoCommand {
public:
    SetEntityLayerCommand(
        engine::IrrlichtSceneService* service,
        core::EntityId entityId,
        core::LayerId oldLayerId,
        core::LayerId newLayerId,
        SceneStructureCallback onStructureChanged,
        EntityMutatedCallback onMutated,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    core::EntityId m_entityId;
    core::LayerId m_oldLayerId;
    core::LayerId m_newLayerId;
    SceneStructureCallback m_onStructureChanged;
    EntityMutatedCallback m_onMutated;
    ProjectDeltaCallback m_onDelta;
};

class CreateEntityCommand final : public QUndoCommand {
public:
    CreateEntityCommand(
        engine::IrrlichtSceneService* service,
        engine::EntityKind kind,
        std::string name,
        core::LayerId layerId,
        const core::Transform& transform,
        SceneStructureCallback onStructureChanged,
        EntityMutatedCallback onSelectEntity,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );
    /** Asset-backed entity creation used by drag-and-drop; keeps the asset path
     *  in the entity snapshot, undo/redo restore and DSJ-FBS journal record. */
    CreateEntityCommand(
        engine::IrrlichtSceneService* service,
        engine::EntityKind kind,
        std::string name,
        core::LayerId layerId,
        const core::Transform& transform,
        SceneStructureCallback onStructureChanged,
        EntityMutatedCallback onSelectEntity,
        ProjectDeltaCallback onDelta,
        std::string assetPath,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;

    [[nodiscard]] core::EntityId createdEntityId() const noexcept { return m_snapshot.id; }

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    engine::EntityKind m_kind{engine::EntityKind::Cube};
    std::string m_name;
    std::string m_assetPath;
    core::LayerId m_layerId;
    core::Transform m_transform;
    engine::SceneEntityRecord m_snapshot;
    bool m_hasSnapshot{false};
    SceneStructureCallback m_onStructureChanged;
    EntityMutatedCallback m_onSelectEntity;
    ProjectDeltaCallback m_onDelta;

    void journalCreation();
};

/**
 * One undo-stack transaction for a prefab drop/instantiation. The factory must
 * itself be transactional and return every created entity (parents before
 * children). Re-running the factory on redo preserves prefab-only components
 * and relationships that a generic SceneEntityRecord snapshot cannot express.
 */
class InstantiatePrefabCommand final : public QUndoCommand {
public:
    using InstantiateFactory = std::function<std::vector<core::EntityId>(std::string* error)>;
    using ErrorCallback = std::function<void(const std::string&)>;

    InstantiatePrefabCommand(engine::IrrlichtSceneService* service,
                             std::string prefabLabel,
                             InstantiateFactory factory,
                             SceneStructureCallback onStructureChanged,
                             EntityMutatedCallback onSelectEntity,
                             ProjectDeltaCallback onDelta = nullptr,
                             ErrorCallback onError = nullptr,
                             QUndoCommand* parent = nullptr);
    void undo() override;
    void redo() override;
    [[nodiscard]] const std::vector<core::EntityId>& createdEntityIds() const noexcept { return m_createdIds; }

private:
    engine::IrrlichtSceneService* m_service{};
    std::string m_prefabLabel;
    InstantiateFactory m_factory;
    SceneStructureCallback m_onStructureChanged;
    EntityMutatedCallback m_onSelectEntity;
    ProjectDeltaCallback m_onDelta;
    ErrorCallback m_onError;
    std::vector<core::EntityId> m_createdIds;
    bool m_everCreated{};
};

class DeleteEntityCommand final : public QUndoCommand {
public:
    DeleteEntityCommand(
        engine::IrrlichtSceneService* service,
        engine::SceneEntityRecord snapshot,
        SceneStructureCallback onStructureChanged,
        EntityMutatedCallback onSelectEntity,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );
    /** Delete several selected roots as one undoable/journaled transaction. */
    DeleteEntityCommand(
        engine::IrrlichtSceneService* service,
        std::vector<core::EntityId> rootEntityIds,
        SceneStructureCallback onStructureChanged,
        EntityMutatedCallback onSelectEntity,
        ProjectDeltaCallback onDelta = nullptr,
        QUndoCommand* parent = nullptr
    );

    void undo() override;
    void redo() override;

private:
    engine::IrrlichtSceneService* m_service{nullptr};
    engine::SceneEntityRecord m_snapshot;
    std::vector<core::EntityId> m_rootIds;
    std::vector<engine::SceneEntityRecord> m_subtreeSnapshots; // parent-before-child restore order
    SceneStructureCallback m_onStructureChanged;
    EntityMutatedCallback m_onSelectEntity;
    ProjectDeltaCallback m_onDelta;
};

} // namespace irrcry::editor
