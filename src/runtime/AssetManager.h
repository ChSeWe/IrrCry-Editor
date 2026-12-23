#pragma once
#include "assets_format/EAsset.h"

#include <cstdint>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <future>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace irrcry::runtime {

struct AssetBlob final {
    std::string virtualPath;
    std::vector<std::uint8_t> bytes;
    std::uint64_t contentHash{0};
};

/** Small thread-safe mounted-directory asset cache; files are loaded on demand. */
class AssetManager final {
public:
    AssetManager();
    ~AssetManager();
    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;

    bool mountDirectory(const std::filesystem::path& directory);
    bool mountEpak(const std::filesystem::path& package,std::string* error=nullptr);
    /** Installs a copy-owning redirect resolver; intended to be created from the project AssetRedirectRegistry. */
    void setPathRedirectResolver(std::function<std::optional<std::string>(std::string_view)> resolver);
    void clearMounts();
    [[nodiscard]] std::shared_ptr<const AssetBlob> load(std::string_view virtualPath);
    /** Queues disk I/O on one bounded worker; the manager must outlive the returned future. */
    [[nodiscard]] std::future<std::shared_ptr<const AssetBlob>> loadAsync(std::string virtualPath);
    [[nodiscard]] std::optional<std::string> loadText(std::string_view virtualPath);
    std::size_t evictUnused();
    void clearCache();
    [[nodiscard]] std::size_t cachedAssetCount() const;

    [[nodiscard]] static std::uint64_t hashBytes(const std::uint8_t* data, std::size_t size) noexcept;
    [[nodiscard]] static bool isSafeVirtualPath(std::string_view path) noexcept;

private:
    [[nodiscard]] std::optional<std::filesystem::path> resolve(std::string_view virtualPath) const;
    struct AsyncRequest {
        std::string path;
        std::promise<std::shared_ptr<const AssetBlob>> promise;
    };
    void workerLoop();

    mutable std::mutex m_mutex;
    std::condition_variable m_queueCondition;
    std::deque<std::shared_ptr<AsyncRequest>> m_requests;
    std::thread m_worker;
    bool m_stopWorker{false};
    std::vector<std::filesystem::path> m_mounts;
    std::vector<assetfmt::Epak> m_packages;
    std::function<std::optional<std::string>(std::string_view)> m_pathRedirectResolver;
    std::unordered_map<std::string, std::shared_ptr<AssetBlob>> m_cache;
};

} // namespace irrcry::runtime
