#pragma once

#include "assets/AssetDatabase.h"
#include "core/Json.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace irrcry::assets {

/** A serializable reference that does not require the target asset to be loaded. */
struct SoftAssetRef final {
    assetfmt::Guid guid{};
    std::string fallbackPath; // UTF-8, project-relative; used during migrations/recovery.

    [[nodiscard]] bool empty() const noexcept { return guid.isZero() && fallbackPath.empty(); }
    [[nodiscard]] core::json::Value toJson() const;
    [[nodiscard]] static bool fromJson(const core::json::Value& value, SoftAssetRef& output,
                                       std::string* error = nullptr);
};

struct ResolvedSoftAssetRef final {
    assetfmt::Guid guid{};
    std::string relativePath;
    assetfmt::AssetType type{assetfmt::AssetType::Unknown};
};

/**
 * Project-scoped compatibility redirects for asset GUIDs and paths.
 * Redirects are resolved transitively, cycle-checked, persisted atomically and
 * deliberately kept separate from the authoritative AssetRegistry.
 */
class AssetRedirectRegistry final {
public:
    static constexpr std::uint32_t SchemaVersion = 1;

    bool addGuidRedirect(const assetfmt::Guid& from, const assetfmt::Guid& to,
                         std::string* error = nullptr);
    bool addPathRedirect(std::string_view from, std::string_view to,
                         std::string* error = nullptr);
    bool removeGuidRedirect(const assetfmt::Guid& from);
    bool removePathRedirect(std::string_view from);

    [[nodiscard]] std::optional<assetfmt::Guid> resolveGuid(const assetfmt::Guid& guid) const;
    [[nodiscard]] std::optional<std::string> resolvePath(std::string_view path) const;
    [[nodiscard]] std::function<std::optional<std::string>(std::string_view)> makePathResolver() const;
    [[nodiscard]] std::optional<ResolvedSoftAssetRef> resolve(
        const SoftAssetRef& reference, const AssetDatabase& database,
        std::string* error = nullptr) const;

    [[nodiscard]] core::json::Value toJson() const;
    bool fromJson(const core::json::Value& value, std::string* error = nullptr);
    bool load(const std::filesystem::path& path, std::string* error = nullptr);
    bool saveAtomic(const std::filesystem::path& path, std::string* error = nullptr) const;

    [[nodiscard]] std::size_t guidRedirectCount() const noexcept { return guidRedirects_.size(); }
    [[nodiscard]] std::size_t pathRedirectCount() const noexcept { return pathRedirects_.size(); }

    [[nodiscard]] static std::optional<std::string> normalizePath(std::string_view path);

private:
    std::map<std::string, std::string, std::less<>> guidRedirects_;
    std::map<std::string, std::string, std::less<>> pathRedirects_;
};

} // namespace irrcry::assets
