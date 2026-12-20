#pragma once
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include "assets_format/EAsset.h"

namespace irrcry::streaming {

struct IoResult { std::filesystem::path path; std::vector<std::byte> bytes; std::optional<assetfmt::Asset> decodedAsset; std::string error; };
using IoCallback = std::function<void(IoResult&&)>;

/** Single-producer I/O worker with a bounded request/completion ring and explicit back-pressure. */
class AsyncIoRing final {
public:
    explicit AsyncIoRing(std::size_t capacity = 128);
    ~AsyncIoRing();
    AsyncIoRing(const AsyncIoRing&) = delete;
    AsyncIoRing& operator=(const AsyncIoRing&) = delete;
    [[nodiscard]] bool request(std::filesystem::path file, IoCallback callback);
    /** Reads and decodes an EAST container on the I/O worker; callback runs from pollCompleted(). */
    [[nodiscard]] bool requestEAsset(std::filesystem::path file, IoCallback callback);
    [[nodiscard]] bool requestEpak(const assetfmt::Epak& archive, const assetfmt::EpakEntry& entry, IoCallback callback);
    /** Reads one EPAK entry and decompresses its EAsset chunks on the I/O worker. */
    [[nodiscard]] bool requestEpakAsset(const assetfmt::Epak& archive, const assetfmt::EpakEntry& entry, IoCallback callback);
    std::size_t pollCompleted(std::size_t maximum = 32);
    void shutdown() noexcept;
    [[nodiscard]] std::size_t pending() const noexcept;
private:
    struct Request { std::filesystem::path file; IoCallback callback; std::function<bool(IoResult&, std::string&)> customRead; };
    struct Completion { IoCallback callback; IoResult result; };
    std::size_t capacity_;
    mutable std::mutex mutex_;
    std::condition_variable wake_, space_;
    std::deque<Request> requests_;
    std::deque<Completion> completions_;
    std::thread worker_;
    bool stopping_{};
    void run() noexcept;
};

struct UploadBudgetConfig { std::size_t maxBytesPerFrame{1024u * 1024u}; double maxMillisecondsPerFrame{2.0}; };
struct UploadBudgetStats { std::size_t uploadedBytes{}; std::size_t uploads{}; double elapsedMilliseconds{}; bool deferred{}; };

/** Render-thread queue. The callback must perform the actual graphics API upload on the context thread. */
class UploadBudget final {
public:
    explicit UploadBudget(UploadBudgetConfig config = {}) : config_(config) {}
    void enqueue(std::size_t bytes, std::function<void()> upload);
    UploadBudgetStats processFrame();
    void clear() noexcept { queue_.clear(); }
    [[nodiscard]] std::size_t queued() const noexcept { return queue_.size(); }
    void setConfig(UploadBudgetConfig config) noexcept { config_ = config; }
private:
    struct Task { std::size_t bytes{}; std::function<void()> upload; };
    UploadBudgetConfig config_;
    std::deque<Task> queue_;
};

} // namespace irrcry::streaming
