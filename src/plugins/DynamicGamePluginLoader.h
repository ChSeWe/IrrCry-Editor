#pragma once

#include "plugins/GamePluginModuleApi.h"
#include "plugins/PluginManifest.h"
#include "plugins/PluginRuntime.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace irrcry::plugins {

struct LoadedGamePlugin final {
    PluginManifest manifest;
    std::filesystem::path manifestPath;
    std::filesystem::path modulePath;
    std::shared_ptr<EngineGamePlugin> instance;
};

struct PluginLoadDiagnostic final {
    std::string message;
};

/**
 * Cross-platform DLL/SO/dylib loader for .eplugin game modules.
 * The returned plugin shared_ptr owns the module mapping through its deleter;
 * therefore plugin code is never unloaded while an instance or its vtable is
 * still reachable.
 */
class DynamicGamePluginLoader final {
public:
    explicit DynamicGamePluginLoader(std::string expectedAbiHash = {});

    [[nodiscard]] const std::string& expectedAbiHash() const noexcept { return expectedAbiHash_; }

    bool load(const std::filesystem::path& manifestFile, LoadedGamePlugin& output,
              PluginLoadDiagnostic* diagnostic = nullptr) const;

    /** Registers one already loaded module with the deterministic manager. */
    bool loadAndRegister(const std::filesystem::path& manifestFile,
                         GamePluginManager& manager,
                         PluginLoadDiagnostic* diagnostic = nullptr) const;

    /**
     * Loads every direct-child *.eplugin in a plugin directory in deterministic
     * path order. Registration is transactional per module; initialization is
     * intentionally left to GamePluginManager::initializeAll() after all
     * manifests/dependencies have been registered.
     */
    bool loadDirectory(const std::filesystem::path& directory,
                      GamePluginManager& manager,
                      std::vector<PluginLoadDiagnostic>* diagnostics = nullptr) const;

private:
    std::string expectedAbiHash_;
};

} // namespace irrcry::plugins
