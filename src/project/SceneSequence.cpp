#include "project/SceneSequence.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace irrcry::project {
namespace {
std::string fold(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::replace(value.begin(), value.end(), '\\', '/');
    return value;
}
}

bool SceneSequenceRuntime::configure(const Project& input, std::string* error) {
    Project normalized = input;
    if (!normalizeBuildScenes(normalized, error)) return false;
    scenes_ = std::move(normalized.scenes);
    loaded_.clear();
    active_.reset();
    return true;
}

bool SceneSequenceRuntime::updateConfiguration(const Project& input, std::string* error) {
    Project normalized = input;
    if (!normalizeBuildScenes(normalized, error)) return false;
    std::vector<std::string> loadedPaths;
    loadedPaths.reserve(loaded_.size());
    for (const auto index : loaded_) {
        if (const auto* scene = sceneAt(index, true)) loadedPaths.push_back(scene->path);
    }
    std::optional<std::string> activePath;
    if (active_) {
        if (const auto* activeScene = sceneAt(*active_, true)) activePath = activeScene->path;
    }
    scenes_ = std::move(normalized.scenes);
    loaded_.clear();
    for (const auto& path : loadedPaths) {
        const auto mapped = find(path);
        if (mapped && sceneAt(*mapped, true) && std::find(loaded_.begin(), loaded_.end(), *mapped) == loaded_.end())
            loaded_.push_back(*mapped);
    }
    active_.reset();
    if (activePath) {
        const auto mapped = find(*activePath);
        if (mapped && sceneAt(*mapped, true)) active_ = *mapped;
    }
    return true;
}

const BuildScene* SceneSequenceRuntime::sceneAt(std::size_t index, bool enabledOnly) const noexcept {
    if (!enabledOnly) return index < scenes_.size() ? &scenes_[index] : nullptr;
    std::size_t buildIndex = 0;
    for (const auto& scene : scenes_) {
        if (!scene.enabled) continue;
        if (buildIndex == index) return &scene;
        ++buildIndex;
    }
    return nullptr;
}

std::optional<std::size_t> SceneSequenceRuntime::find(std::string_view path) const noexcept {
    const auto key = fold(std::string(path));
    std::size_t buildIndex = 0;
    for (const auto& scene : scenes_) {
        if (!scene.enabled) continue;
        if (fold(scene.path) == key) return buildIndex;
        ++buildIndex;
    }
    return std::nullopt;
}

std::optional<std::size_t> SceneSequenceRuntime::adjacent(std::size_t current, int direction) const noexcept {
    if (direction == 0) return std::nullopt;
    const auto count = static_cast<std::size_t>(std::count_if(scenes_.begin(), scenes_.end(),
        [](const BuildScene& scene) { return scene.enabled; }));
    if (direction > 0) return current + 1 < count ? std::optional<std::size_t>{current + 1} : std::nullopt;
    return current > 0 && current <= count ? std::optional<std::size_t>{current - 1} : std::nullopt;
}

bool SceneSequenceRuntime::transitionTo(std::size_t index, SceneLoadMode mode,
                                        const LoadHandler& loadHandler,
                                        const UnloadHandler& unloadHandler,
                                        std::string* error) {
    const auto* scene = sceneAt(index, true);
    if (!scene) { if (error) *error = "build scene index is out of range or disabled"; return false; }
    if (!loadHandler) { if (error) *error = "no scene load handler is installed"; return false; }
    if (std::find(loaded_.begin(), loaded_.end(), index) != loaded_.end()) {
        active_ = index;
        return true;
    }

    // Load first. A failed replacement leaves the current active scene intact.
    if (!loadHandler(*scene, mode, error)) return false;
    if (mode == SceneLoadMode::Replace) {
        // Replace handlers own engine-level destruction. The sequence state is
        // only updated after a successful load to avoid lying about the active scene.
        loaded_.assign(1, index);
    } else {
        loaded_.push_back(index);
    }
    active_ = index;

    if (mode == SceneLoadMode::Replace && unloadHandler) {
        // The host may keep auxiliary resources, but old scene indices are no
        // longer considered loaded after a successful replace.
        (void)unloadHandler;
    }
    return true;
}

bool SceneSequenceRuntime::unload(std::size_t index, const UnloadHandler& handler, std::string* error) {
    const auto it = std::find(loaded_.begin(), loaded_.end(), index);
    if (it == loaded_.end()) { if (error) *error = "scene is not currently loaded"; return false; }
    if (!handler) { if (error) *error = "no scene unload handler is installed"; return false; }
    if (index == 0 && loaded_.size() == 1) { if (error) *error = "cannot unload the only loaded startup scene"; return false; }
    const auto* scene = sceneAt(index, true);
    if (!scene || !handler(*scene, error)) return false;
    loaded_.erase(it);
    if (active_ && *active_ == index) active_ = loaded_.empty() ? std::nullopt : std::optional<std::size_t>{loaded_.back()};
    return true;
}

void SceneSequenceRuntime::reset() noexcept {
    loaded_.clear();
    active_.reset();
}

} // namespace irrcry::project
