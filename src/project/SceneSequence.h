#pragma once

#include "project/ProjectFile.h"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace irrcry::project {

enum class SceneLoadMode : unsigned char { Replace, Additive };

struct SceneTransition final {
    std::size_t buildIndex{};
    BuildScene scene;
    SceneLoadMode mode{SceneLoadMode::Replace};
};

/**
 * Runtime-facing helper for Unity-style Build Settings scene order.
 * Index 0 is the startup scene; indices >0 are additional scenes that can be
 * transitioned to by events/gameplay. The host supplies actual load/unload IO.
 */
class SceneSequenceRuntime final {
public:
    using LoadHandler = std::function<bool(const BuildScene&, SceneLoadMode, std::string*)>;
    using UnloadHandler = std::function<bool(const BuildScene&, std::string*)>;

    bool configure(const Project& project, std::string* error=nullptr);
    /** Reconfigure an edited Build Settings list while preserving loaded scenes by their project-relative path. */
    bool updateConfiguration(const Project& project, std::string* error=nullptr);
    [[nodiscard]] const std::vector<BuildScene>& scenes() const noexcept { return scenes_; }
    [[nodiscard]] std::optional<std::size_t> activeBuildIndex() const noexcept { return active_; }
    [[nodiscard]] const std::vector<std::size_t>& loadedBuildIndices() const noexcept { return loaded_; }
    [[nodiscard]] const BuildScene* sceneAt(std::size_t index, bool enabledOnly=true) const noexcept;
    [[nodiscard]] std::optional<std::size_t> find(std::string_view path) const noexcept;
    [[nodiscard]] std::optional<std::size_t> adjacent(std::size_t current, int direction) const noexcept;

    bool transitionTo(std::size_t buildIndex, SceneLoadMode mode,
                      const LoadHandler& load, const UnloadHandler& unload,
                      std::string* error=nullptr);
    bool unload(std::size_t buildIndex, const UnloadHandler& handler,
                std::string* error=nullptr);
    void reset() noexcept;

private:
    std::vector<BuildScene> scenes_;
    std::vector<std::size_t> loaded_;
    std::optional<std::size_t> active_;
};

} // namespace irrcry::project
