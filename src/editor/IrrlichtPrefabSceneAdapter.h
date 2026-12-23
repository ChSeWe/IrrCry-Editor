#pragma once

#include "engine/IrrlichtSceneService.h"
#include "prefab/PrefabSystem.h"

#include <filesystem>
#include <vector>

namespace irrcry::editor {

/**
 * Loads all sibling .eprefab assets, resolves inheritance/nested instances and creates
 * scene entities through IrrlichtSceneService. Parent relationships are retained as
 * PrefabInstanceComponent metadata because the current editor scene bridge is not a
 * transform-hierarchy API.
 */
[[nodiscard]] bool instantiatePrefabAsset(const std::filesystem::path& assetPath,
                                          engine::IrrlichtSceneService& scene,
                                          prefab::Diagnostic* diagnostic = nullptr);

/** Transactional variant used by editor undo commands and viewport drag-and-drop. */
[[nodiscard]] bool instantiatePrefabAsset(const std::filesystem::path& assetPath,
                                          engine::IrrlichtSceneService& scene,
                                          const core::Vec3& worldOffset,
                                          std::vector<core::EntityId>* createdEntityIds,
                                          prefab::Diagnostic* diagnostic = nullptr);

} // namespace irrcry::editor
