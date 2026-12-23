#pragma once

#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::plugins {

/** Shared editor/game plugin package manifest (.eplugin), schema version 1. */
struct PluginManifest final {
    std::uint32_t schemaVersion{1};
    std::string id;
    std::string version;
    std::string abiHash; // SHA-256 hex of the plugin ABI descriptor.
    // Optional for schema-v1 backwards compatibility. Build/game plugin type
    // and phase mirror the generated feature-plugin catalog.
    std::string type{"Runtime"};
    std::string loadingPhase{"Core"};
    std::vector<std::string> capabilities;
    std::vector<std::string> dependencies;
    std::string editorModule;
    std::string gameModule;

    [[nodiscard]] bool hasEditorModule() const noexcept { return !editorModule.empty(); }
    [[nodiscard]] bool hasGameModule() const noexcept { return !gameModule.empty(); }
};

struct ManifestDiagnostic final {
    std::string message;
    std::size_t offset{};
};

/** Parse and validate an .eplugin JSON document (1 MiB maximum). */
bool parseManifest(std::string_view json, PluginManifest& output,
                   ManifestDiagnostic* diagnostic = nullptr,
                   std::string_view expectedAbiHash = {});

/** Load a manifest and optionally verify that declared module files exist in-package. */
bool loadManifest(const std::filesystem::path& file, PluginManifest& output,
                  ManifestDiagnostic* diagnostic = nullptr,
                  std::string_view expectedAbiHash = {},
                  bool requireModuleFiles = false);

} // namespace irrcry::plugins
