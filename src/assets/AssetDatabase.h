#pragma once

#include "assets_format/EAsset.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::assets {

struct AssetRecord final {
    assetfmt::Guid guid{};
    std::string relativePath; // UTF-8, '/' separators, project-root relative
    assetfmt::AssetType type{assetfmt::AssetType::Unknown};
    std::uint64_t sizeBytes{};
    std::int64_t modifiedTimeTicks{};
};

struct AssetDatabaseDiagnostic final {
    std::string message;
};

/**
 * Project-scoped authoritative GUID registry.
 *
 * Registry location: <project>/.irrcry/AssetRegistry.json. GUIDs are generated
 * once and persisted; renames must be expressed through renameAsset() so that
 * the GUID remains stable. Cooked .easset and .eprefab embedded GUIDs are
 * authoritative and checked for collisions during refresh.
 *
 * The class is intentionally single-writer: editor mutation/refresh calls must
 * be serialized on the editor thread. Readers may snapshot records with records().
 */
class AssetDatabase final {
public:
    explicit AssetDatabase(std::filesystem::path projectRoot = {});

    bool open(AssetDatabaseDiagnostic* diagnostic = nullptr);
    bool refresh(AssetDatabaseDiagnostic* diagnostic = nullptr);
    bool save(AssetDatabaseDiagnostic* diagnostic = nullptr) const;

    bool registerAsset(std::string_view relativePath, assetfmt::AssetType type,
                       const assetfmt::Guid& guid, AssetDatabaseDiagnostic* diagnostic = nullptr);
    bool renameAsset(std::string_view oldRelativePath, std::string_view newRelativePath,
                     AssetDatabaseDiagnostic* diagnostic = nullptr);
    bool removeAsset(std::string_view relativePath, AssetDatabaseDiagnostic* diagnostic = nullptr);

    [[nodiscard]] const AssetRecord* findByPath(std::string_view relativePath) const noexcept;
    [[nodiscard]] const AssetRecord* findByGuid(const assetfmt::Guid& guid) const noexcept;
    [[nodiscard]] std::optional<std::string> pathForGuid(const assetfmt::Guid& guid) const;
    [[nodiscard]] std::vector<AssetRecord> records() const;
    [[nodiscard]] const std::filesystem::path& projectRoot() const noexcept { return projectRoot_; }
    [[nodiscard]] const std::filesystem::path& registryPath() const noexcept { return registryPath_; }

    [[nodiscard]] static std::optional<assetfmt::AssetType> inferAssetType(std::string_view path) noexcept;

private:
    bool normalizeRelative(std::string_view input, std::string& output,
                           AssetDatabaseDiagnostic* diagnostic) const;
    bool rebuildGuidIndex(AssetDatabaseDiagnostic* diagnostic = nullptr);
    [[nodiscard]] assetfmt::Guid makeGuid() const;

    std::filesystem::path projectRoot_;
    std::filesystem::path registryPath_;
    std::map<std::string, AssetRecord, std::less<>> byPath_;
    std::map<std::string, std::string, std::less<>> pathByGuid_;
    bool opened_{false};
};

} // namespace irrcry::assets
