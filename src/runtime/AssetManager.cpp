#include "runtime/AssetManager.h"
#include "core/Utf8Path.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <cstring>

namespace irrcry::runtime {
namespace { constexpr std::size_t MaxQueuedLoads = 128u; }

AssetManager::AssetManager() : m_worker([this] { workerLoop(); }) {}

AssetManager::~AssetManager() {
    {
        std::lock_guard lock(m_mutex);
        m_stopWorker = true;
    }
    m_queueCondition.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

void AssetManager::workerLoop() {
    for (;;) {
        std::shared_ptr<AsyncRequest> request;
        {
            std::unique_lock lock(m_mutex);
            m_queueCondition.wait(lock, [this] { return m_stopWorker || !m_requests.empty(); });
            if (m_requests.empty() && m_stopWorker) return;
            request = std::move(m_requests.front());
            m_requests.pop_front();
        }
        try {
            request->promise.set_value(load(request->path));
        } catch (...) {
            request->promise.set_exception(std::current_exception());
        }
    }
}

std::future<std::shared_ptr<const AssetBlob>> AssetManager::loadAsync(std::string virtualPath) {
    auto request = std::make_shared<AsyncRequest>();
    request->path = std::move(virtualPath);
    auto future = request->promise.get_future();
    {
        std::lock_guard lock(m_mutex);
        if (m_stopWorker || m_requests.size() >= MaxQueuedLoads) {
            // Fail fast rather than allowing an unbounded load queue to consume RAM.
            request->promise.set_value({});
            return future;
        }
        m_requests.push_back(request);
    }
    m_queueCondition.notify_one();
    return future;
}

bool AssetManager::mountEpak(const std::filesystem::path& package,std::string* error) {
    assetfmt::Epak pak;
    if(!assetfmt::readEpak(package,pak,error)) return false;
    std::lock_guard lock(m_mutex);
    const auto duplicate=std::find_if(m_packages.begin(),m_packages.end(),[&](const auto& p){return p.file==pak.file;});
    if(duplicate==m_packages.end()) m_packages.push_back(std::move(pak));
    return true;
}

bool AssetManager::mountDirectory(const std::filesystem::path& directory) {
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(directory, ec);
    if (ec || !std::filesystem::is_directory(canonical, ec) || ec) return false;
    std::lock_guard lock(m_mutex);
    if (std::find(m_mounts.begin(), m_mounts.end(), canonical) == m_mounts.end()) m_mounts.push_back(canonical);
    return true;
}

void AssetManager::setPathRedirectResolver(std::function<std::optional<std::string>(std::string_view)> resolver) {
    std::lock_guard lock(m_mutex);
    m_pathRedirectResolver = std::move(resolver);
    m_cache.clear(); // Old aliases may point at a different cache identity now.
}

void AssetManager::clearMounts() {
    std::lock_guard lock(m_mutex);
    m_mounts.clear();
    m_packages.clear();
    m_cache.clear();
}

bool AssetManager::isSafeVirtualPath(std::string_view path) noexcept {
    if (path.empty()) return false;
    if (path.find('\0') != std::string_view::npos) return false;
    const std::string normalized(path);
    if (normalized.front() == '/' || normalized.front() == '\\' || normalized.find(':') != std::string::npos) return false;
    std::string portable = normalized;
    std::replace(portable.begin(), portable.end(), '\\', '/');
    // Validate as UTF-8 slash-separated virtual segments without constructing
    // a narrow native path (which would use the Windows active code page).
    std::size_t begin = 0;
    while (begin <= portable.size()) {
        const auto end = portable.find('/', begin);
        const auto segment = std::string_view(portable).substr(
            begin, end == std::string::npos ? portable.size() - begin : end - begin);
        if (segment == "..") return false;
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return true;
}

std::optional<std::filesystem::path> AssetManager::resolve(std::string_view virtualPath) const {
    if (!isSafeVirtualPath(virtualPath)) return std::nullopt;
    std::string portable(virtualPath);
    std::replace(portable.begin(), portable.end(), '\\', '/');
    const std::filesystem::path relative = core::pathFromUtf8(portable);
    for (const auto& root : m_mounts) {
        const auto candidate = (root / relative).lexically_normal();
        std::error_code ec;
        const auto canonical = std::filesystem::weakly_canonical(candidate, ec);
        if (ec) continue;
        auto rel = canonical.lexically_relative(root);
        if (rel.empty() || (!rel.empty() && *rel.begin() == "..")) continue;
        if (std::filesystem::is_regular_file(canonical, ec) && !ec) return canonical;
    }
    return std::nullopt;
}

std::uint64_t AssetManager::hashBytes(const std::uint8_t* data, std::size_t size) noexcept {
    std::uint64_t hash = 14695981039346656037ull;
    for (std::size_t i = 0; i < size; ++i) { hash ^= data[i]; hash *= 1099511628211ull; }
    return hash;
}

std::shared_ptr<const AssetBlob> AssetManager::load(std::string_view virtualPath) {
    Profiler::Scope profile(Profiler::global(), "Assets.Load");
    if (!isSafeVirtualPath(virtualPath)) return {};
    std::lock_guard lock(m_mutex);
    std::string key(virtualPath);
    if (m_pathRedirectResolver) {
        const auto redirected = m_pathRedirectResolver(key);
        if (!redirected || !isSafeVirtualPath(*redirected)) return {};
        key = *redirected;
    }
    if (const auto it = m_cache.find(key); it != m_cache.end()) return it->second;
    std::vector<std::uint8_t> bytes;
    if (const auto path = resolve(key)) {
        std::ifstream file(*path, std::ios::binary);
        if (!file) return {};
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        if (!file.eof() && file.fail()) return {};
    } else {
        bool found=false;
        for (const auto& package : m_packages) {
            if (const auto* entry=package.findPath(key)) {
                std::vector<std::byte> packed; std::string error;
                if(!package.read(*entry,packed,&error)) return {};
                bytes.resize(packed.size());
                if(!packed.empty()) std::memcpy(bytes.data(),packed.data(),packed.size());
                found=true; break;
            }
        }
        if(!found) return {};
    }
    auto blob = std::make_shared<AssetBlob>();
    blob->virtualPath = key;
    blob->bytes = std::move(bytes);
    blob->contentHash = hashBytes(blob->bytes.data(), blob->bytes.size());
    m_cache.emplace(key, blob);
    return blob;
}

std::optional<std::string> AssetManager::loadText(std::string_view virtualPath) {
    auto asset = load(virtualPath);
    if (!asset) return std::nullopt;
    return std::string(asset->bytes.begin(), asset->bytes.end());
}

std::size_t AssetManager::evictUnused() {
    std::lock_guard lock(m_mutex);
    std::size_t removed = 0;
    for (auto it = m_cache.begin(); it != m_cache.end();) {
        if (it->second.use_count() == 1) { it = m_cache.erase(it); ++removed; }
        else ++it;
    }
    return removed;
}

void AssetManager::clearCache() { std::lock_guard lock(m_mutex); m_cache.clear(); }
std::size_t AssetManager::cachedAssetCount() const { std::lock_guard lock(m_mutex); return m_cache.size(); }

} // namespace irrcry::runtime
