#pragma once
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
#include "graphics/lighting/InstantRadianceCache.h"
#endif

#include "assets_format/EAsset.h"
#include "graphics/foliage/Foliage.h"
#include "graphics/sort/RenderSort.h"
#include "jobs/JobSystem.h"
#include "jobs/FrameArena.h"
#include "runtime/AITickScheduler.h"
#include "streaming/AsyncIoRing.h"
#include "streaming/PhysicsStreaming.h"
#include "streaming/WorldManifest.h"
#if IRRCRY_ENABLE_CSSP_SCHEDULER
#include "streaming/cssp/ChronoStrideScheduler.h"
#endif

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace irrcry::streaming {

struct OpenWorldRuntimeConfig {
    std::filesystem::path assetRoot{"assets"};
    std::size_t ioCapacity{128};
    std::size_t maxIoCompletionsPerFrame{8};
    std::size_t maxRequestsPerFrame{16};
    std::size_t maxUploadTasksQueued{128};
    std::size_t uploadChunkBytes{256u * 1024u};
    std::size_t maxUploadBytesPerFrame{2u * 1024u * 1024u};
    double maxUploadMillisecondsPerFrame{2.0};
    int navTileRadius{2};
    float physicsCellSize{128.0f};
    int physicsNeighbourRadius{1};
    float visibilityProjectionScale{900.0f};
    float minimumFeaturePixels{1.5f};
    std::size_t visibilityEvaluationsPerFrame{128};
    std::uint64_t retryDelayFrames{30};
};

/**
 * Backend callbacks are invoked from tick() on the thread that constructed the runtime.
 * GPU callbacks must only issue work against the current Irrlicht/OpenGL context. The
 * stream orchestrator itself has no Qt/OpenGL dependency and can therefore be tested headless.
 */
struct OpenWorldBackend {
    std::function<bool(const StreamRequest&, const assetfmt::Asset&, std::string&)> beginAsset;
    std::function<bool(const StreamRequest&, const assetfmt::Asset&, std::size_t chunkIndex,
                       std::size_t byteOffset, std::span<const std::byte>, std::string&)> uploadAssetChunk;
    std::function<bool(const StreamRequest&, const assetfmt::Asset&, std::string&)> finishAsset;
    /** Optional transactional registration hooks for streamed physics/nav payloads. */
    std::function<bool(const StreamRequest&, const assetfmt::Asset&, std::string&)> registerCollisionAsset;
    std::function<void(const StreamRequest&)> unregisterCollisionAsset;
    std::function<bool(const StreamRequest&, const assetfmt::Asset&, std::string&)> registerNavigationTile;
    std::function<void(const StreamRequest&)> unregisterNavigationTile;
    std::function<void(const StreamRequest&)> unloadAsset;
    std::function<void(CellCoord, bool)> setPhysicsCellActive;
    /** Called once per fixed physics substep (default 1/60 s, max three per frame). */
    std::function<void(double)> stepPhysics;
    std::function<void(std::span<const std::uint64_t>)> dispatchAiTicks;
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    std::function<void(std::span<const std::uint64_t>)> dispatchCsspTicks;
    std::function<void(const cssp::PromotionEvent&)> stridePromoted;
#endif
    std::function<void(std::span<const VisibilityResult>)> updateVisibility;
    std::function<void(std::span<const graphics::foliage::FoliageBatch>)> submitFoliageBatches;
    std::function<void(std::vector<graphics::DrawItem>&)> collectRenderItems;
    std::function<void(std::span<const graphics::DrawItem>)> submitSortedRenderItems;
    std::function<void(const StreamRequest&, std::string_view)> reportError;
};

struct OpenWorldFrameInput {
    Vec3 camera{};
    CellCoord playerCell{};
    std::uint64_t frameIndex{};
    double deltaSeconds{};
    std::size_t cellEvaluations{}; // zero uses manifest budget
};

struct OpenWorldFrameStats {
    std::size_t cellsEvaluated{};
    std::size_t visibleCells{};
    std::size_t visibilityEvaluated{};
    std::size_t ioCompleted{};
    std::size_t requestsDeferred{};
    std::size_t assetsStarted{};
    std::size_t assetsFinished{};
    std::size_t assetsFailed{};
    std::size_t uploadTasksQueued{};
    UploadBudgetStats uploads{};
    FixedStepResult physicsStep{};
    std::size_t activePhysicsCells{};
    std::size_t activeNavTiles{};
    std::size_t aiAgents{};
    std::size_t aiTicks{};
    std::size_t csspTicks{};
    std::size_t csspPromotions{};
    std::size_t foliageBatches{};
};

/**
 * End-to-end Rev. 7 world runtime. It consumes WorldManifest plans, reads EAST files on
 * a bounded worker, decodes them off the frame thread, and feeds bounded upload chunks to
 * the render-thread backend. Residency failures are invalidated and retried with backoff.
 */
class OpenWorldRuntime final {
public:
    explicit OpenWorldRuntime(OpenWorldRuntimeConfig config = {}, OpenWorldBackend backend = {});
    ~OpenWorldRuntime();
    OpenWorldRuntime(const OpenWorldRuntime&) = delete;
    OpenWorldRuntime& operator=(const OpenWorldRuntime&) = delete;

    bool loadManifest(const std::filesystem::path& manifestFile, std::string* error = nullptr);
    bool setManifest(WorldManifest manifest, std::string* error = nullptr);
    void setBackend(OpenWorldBackend backend);
    [[nodiscard]] bool isConfigured() const noexcept { return static_cast<bool>(world_); }

    /** Must be called once per frame on the construction/render thread. */
    OpenWorldFrameStats tick(const OpenWorldFrameInput& input);
    void shutdown() noexcept;

    [[nodiscard]] jobs::JobSystem& jobs() noexcept { return jobs_; }
    [[nodiscard]] jobs::FrameArena& frameArena() noexcept { return frameArena_.current(); }
    [[nodiscard]] runtime::AITickScheduler& aiScheduler() noexcept { return aiScheduler_; }
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    [[nodiscard]] cssp::ChronoStrideScheduler& csspScheduler() noexcept { return csspScheduler_; }
#endif
    [[nodiscard]] graphics::foliage::FoliageManager& foliage() noexcept { return foliage_; }
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
    [[nodiscard]] graphics::lighting::InstantRadianceCache& instantRadianceCache() noexcept { return radianceCache_; }
#endif
    [[nodiscard]] const WorldManifest* manifest() const noexcept { return manifest_ ? &*manifest_ : nullptr; }
    [[nodiscard]] std::size_t pendingIo() const noexcept { return io_.pending(); }
    [[nodiscard]] std::size_t pendingUploads() const noexcept;
    [[nodiscard]] std::size_t residentResources() const noexcept { return resident_.size(); }

private:
    struct ResourceKey {
        CellCoord cell{};
        int lod{};
        StreamResourceKind kind{StreamResourceKind::WorldLod};
        bool collision{};
        std::string asset;
        friend bool operator==(const ResourceKey&, const ResourceKey&) = default;
    };
    struct ResourceKeyHash { std::size_t operator()(const ResourceKey& key) const noexcept; };
    struct PendingLoad { StreamRequest request; std::uint64_t token{}; };
    struct UploadWork {
        StreamRequest request;
        ResourceKey key;
        std::uint64_t token{};
        std::shared_ptr<assetfmt::Asset> asset;
        std::size_t chunkIndex{};
        std::size_t byteOffset{};
        std::size_t byteCount{};
        bool first{};
        bool last{};
    };

    OpenWorldRuntimeConfig config_;
    OpenWorldBackend backend_;
    std::thread::id renderThread_;
    AsyncIoRing io_;
    UploadBudget uploadBudget_;
    jobs::JobSystem jobs_;
    jobs::DoubleBufferedFrameArena frameArena_;
    runtime::AITickScheduler aiScheduler_;
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    cssp::ChronoStrideScheduler csspScheduler_;
    std::vector<std::uint64_t> dueCsspScratch_;
#endif
    graphics::foliage::FoliageManager foliage_;
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
    graphics::lighting::InstantRadianceCache radianceCache_;
#endif
    FixedStepClock physicsClock_;
    PhysicsChunkStreamer physicsStreamer_;
    std::unique_ptr<WorldStreamer> world_;
    std::unique_ptr<NavMeshTileStreamer> nav_;
    std::optional<WorldManifest> manifest_;
    TimeSlicedVisibility visibility_;
    std::deque<PendingLoad> deferredLoads_;
    std::deque<UploadWork> uploadWork_;
    std::unordered_map<ResourceKey, std::uint64_t, ResourceKeyHash> epochs_;
    std::unordered_set<ResourceKey, ResourceKeyHash> inFlight_;
    std::unordered_set<ResourceKey, ResourceKeyHash> resident_;
    std::unordered_map<ResourceKey, std::uint64_t, ResourceKeyHash> retryAfter_;
    std::unordered_map<CellCoord, NavMeshTile, CellCoordHash> navTiles_;
    // Retained vector capacity avoids recurring frame-loop allocations after warm-up.
    std::vector<std::uint64_t> dueAiScratch_;
    std::vector<VisibilityResult> visibilityScratch_;
    std::vector<graphics::foliage::FoliageBatch> foliageScratch_;
    std::vector<graphics::DrawItem> renderItemsScratch_;
    std::uint64_t currentFrame_{};
    std::size_t startedThisFrame_{};
    std::size_t finishedThisFrame_{};
    std::size_t failedThisFrame_{};
    bool stopped_{};

    void requireRenderThread() const;
    [[nodiscard]] ResourceKey makeKey(const StreamRequest& request) const;
    [[nodiscard]] std::optional<std::filesystem::path> resolveAssetPath(std::string_view path, std::string& error) const;
    void queueLoad(StreamRequest request);
    void flushDeferredLoads(std::size_t budget);
    void onIoComplete(StreamRequest request, ResourceKey key, std::uint64_t token, IoResult&& result);
    void enqueueAssetUploads(StreamRequest request, ResourceKey key, std::uint64_t token,
                             std::shared_ptr<assetfmt::Asset> asset);
    void pumpUploadQueue(std::size_t maxTasks);
    void handleLoadFailure(const StreamRequest& request, const ResourceKey& key,
                           std::uint64_t token, std::string_view error);
    void unload(const StreamRequest& request);
    [[nodiscard]] bool tokenCurrent(const ResourceKey& key, std::uint64_t token) const noexcept;
    void report(const StreamRequest& request, std::string_view error) const noexcept;
};

} // namespace irrcry::streaming
