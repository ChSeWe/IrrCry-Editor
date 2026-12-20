#pragma once

#include "engine/IrrlichtSceneService.h"
#include "prefab/PrefabSystem.h"

#include <filesystem>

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

} // namespace irrcry::editor
