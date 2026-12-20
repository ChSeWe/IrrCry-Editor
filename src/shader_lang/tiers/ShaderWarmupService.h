#pragma once
#include "shader_lang/tiers/TierVariantCompiler.h"
#include "shader_lang/tiers/WarmupManifest.h"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace irrcry::shader::tiers {

/** Identifies the GL driver/cache generation a warmup was built against; part of the cache key. */
struct DriverFingerprint {
    std::string renderer{"unknown"};
    std::string version{"unknown"};
    /** Tab/newline-free single-line key used in the cache index header. */
    [[nodiscard]] std::string key() const;
};

struct WarmupStats {
    std::size_t entries{};  // manifest entries (or assets) processed
    std::size_t compiled{};  // tier variants compiled because the cache key missed
    std::size_t reused{};   // warm entries served from the persisted driver cache
    std::size_t failed{};   // source-load or compile failures
    std::string firstError;
};

/** Loads the raw .eshader text of an asset; returns nullopt and fills error when unavailable. */
using ShaderSourceLoader = std::function<std::optional<std::string>(const std::string& assetPath, std::string& error)>;

/**
 * Compiles warmup-manifest tier variants and persists the generated GLSL sources in a
 * driver-keyed disk cache. A warmup entry is reused only when the cached (asset, tier,
 * source hash, variant hash, target, driver fingerprint) still matches, so an unchanged
 * asset set re-warms without invoking the tier compiler. Not thread-safe; call from one
 * thread (the editor asset-load path owns it).
 */
class ShaderWarmupService final {
public:
    struct CachedVariant {
        Tier tier{Tier::Low};
        std::uint64_t sourceHash{};
        std::uint64_t variantHash{};
        std::string vertexSource;
        std::string fragmentSource;
    };

    ShaderWarmupService(TierVariantCompiler compiler, std::filesystem::path cacheDirectory);

    /** Warms exactly the manifest entries; entries missing from the manifest stay cold. */
    [[nodiscard]] WarmupStats warmup(const WarmupManifest& manifest, shader::Target target,
                                     const DriverFingerprint& driver, const ShaderSourceLoader& loader,
                                     std::string* error = nullptr);
    /** Auto-mode warmup for the given assets; fills manifestOut with the effective entries/hashes. */
    [[nodiscard]] WarmupStats warmupAll(const std::vector<std::string>& assetPaths, shader::Target target,
                                        const DriverFingerprint& driver, const ShaderSourceLoader& loader,
                                        WarmupManifest* manifestOut = nullptr, std::string* error = nullptr);

    /** Returns the warmed variant of the last warmup run; nullopt when cold. */
    [[nodiscard]] std::optional<CachedVariant> lookup(const std::string& assetPath, Tier tier) const;
    [[nodiscard]] std::size_t cachedCount() const noexcept { return cache_.size(); }
    [[nodiscard]] const std::filesystem::path& cacheDirectory() const noexcept { return cacheDirectory_; }

    [[nodiscard]] static std::uint64_t hashSource(std::string_view source) noexcept;

private:
    struct CacheEntry {
        Tier tier{Tier::Low};
        std::uint64_t sourceHash{};
        std::uint64_t variantHash{};
        std::string blobName;
    };
    using CacheKey = std::pair<std::string, Tier>;
    // Entries of the persisted index that belong to the active target+driver generation.
    std::map<CacheKey, CacheEntry> index_;
    // Variants compiled by warmupAll while building its manifest, reused by the warmup walk.
    std::map<CacheKey, Variant> staged_;

    void warmupEntry(const std::string& assetPath, Tier tier,
                     const std::string& source, shader::Target target, WarmupStats& stats, bool& indexDirty);
    void readIndex(shader::Target target, const DriverFingerprint& driver);
    void writeIndex(shader::Target target, const DriverFingerprint& driver, std::string* error) const;
    [[nodiscard]] bool readBlob(const std::string& blobName, std::string& vertexSource,
                                std::string& fragmentSource) const;
    void writeBlob(const std::string& blobName, const std::string& vertexSource,
                   const std::string& fragmentSource, std::string* error) const;

    TierVariantCompiler compiler_;
    std::filesystem::path cacheDirectory_;
    std::map<CacheKey, CachedVariant> cache_;
    bool indexLoaded_{};
};

} // namespace irrcry::shader::tiers
