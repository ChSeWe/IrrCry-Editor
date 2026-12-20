#include "core/Utf8Path.h"
#include "streaming/OpenWorldRuntime.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace irrcry::streaming {
namespace {
std::size_t mixHash(std::size_t h, std::size_t v) noexcept {
    return h ^ (v + static_cast<std::size_t>(0x9e3779b97f4a7c15ull) + (h << 6u) + (h >> 2u));
}
}

std::size_t OpenWorldRuntime::ResourceKeyHash::operator()(const ResourceKey& k) const noexcept {
    std::size_t h = CellCoordHash{}(k.cell);
    h = mixHash(h, std::hash<int>{}(k.lod));
    h = mixHash(h, std::hash<unsigned>{}(static_cast<unsigned>(k.kind)));
    h = mixHash(h, std::hash<bool>{}(k.collision));
    h = mixHash(h, std::hash<std::string>{}(k.asset));
    return h;
}

OpenWorldRuntime::OpenWorldRuntime(OpenWorldRuntimeConfig config, OpenWorldBackend backend)
    : config_(std::move(config)), backend_(std::move(backend)), renderThread_(std::this_thread::get_id()),
      io_(std::max<std::size_t>(config_.ioCapacity, 1)),
      uploadBudget_({std::max<std::size_t>(config_.maxUploadBytesPerFrame, 1),
                     std::max(0.01, config_.maxUploadMillisecondsPerFrame)}),
      jobs_(std::max<std::size_t>(1, std::thread::hardware_concurrency() > 1
          ? std::thread::hardware_concurrency() - 1 : 1)),
      physicsClock_(1.0 / 60.0, 3, 0.25),
      physicsStreamer_(config_.physicsCellSize, config_.physicsNeighbourRadius) {
    config_.maxIoCompletionsPerFrame = std::max<std::size_t>(1, config_.maxIoCompletionsPerFrame);
    config_.maxRequestsPerFrame = std::max<std::size_t>(1, config_.maxRequestsPerFrame);
    config_.maxUploadTasksQueued = std::max<std::size_t>(1, config_.maxUploadTasksQueued);
    config_.uploadChunkBytes = std::max<std::size_t>(1, config_.uploadChunkBytes);
    config_.uploadChunkBytes = std::min(config_.uploadChunkBytes,
        std::max<std::size_t>(1, config_.maxUploadBytesPerFrame));
}

OpenWorldRuntime::~OpenWorldRuntime() { shutdown(); }

void OpenWorldRuntime::requireRenderThread() const {
    if (std::this_thread::get_id() != renderThread_)
        throw std::logic_error("OpenWorldRuntime::tick/backend operations must run on the construction/render thread");
}

void OpenWorldRuntime::setBackend(OpenWorldBackend backend) {
    requireRenderThread();
    backend_ = std::move(backend);
}

bool OpenWorldRuntime::loadManifest(const std::filesystem::path& file, std::string* error) {
    requireRenderThread();
    WorldManifest parsed;
    if (!loadWorldManifest(file, parsed, error)) return false;
    if (!setManifest(std::move(parsed), error)) return false;
    if (config_.assetRoot.empty()) config_.assetRoot = file.parent_path();
    return true;
}

bool OpenWorldRuntime::setManifest(WorldManifest manifest, std::string* error) {
    requireRenderThread();
    if (manifest.schemaVersion != 1) {
        if (error) *error = "unsupported world manifest schema";
        return false;
    }
    auto nextWorld = std::make_unique<WorldStreamer>(manifest.config);
    for (auto& cell : manifest.cells) {
        if (!nextWorld->addCell(cell)) {
            if (error) *error = "world manifest contains a cell without streamable resources";
            return false;
        }
    }
    auto nextNav = std::make_unique<NavMeshTileStreamer>(config_.navTileRadius);
    if (!nextNav->setTiles(manifest.navTiles)) {
        if (error) *error = "world manifest contains invalid or duplicate navigation tiles";
        return false;
    }

    // Manifest replacement is a residency transaction: release old backend resources on
    // the render thread and invalidate outstanding asynchronous generations before swapping.
    if (world_ || nav_) {
        std::vector<ResourceKey> oldResident(resident_.begin(), resident_.end());
        for (const auto& key : oldResident) {
            StreamRequest request{key.cell, key.lod, key.asset, 0, key.collision, key.kind};
            unload(request);
        }
        for (const auto& change : physicsStreamer_.clear())
            if (backend_.setPhysicsCellActive) backend_.setPhysicsCellActive(change.cell, false);
        deferredLoads_.clear();
        uploadWork_.clear();
        uploadBudget_.clear();
        // Never reset generation counters while an older I/O completion may still arrive:
        // a reset could let an old token collide with a new request for the same key.
        for (auto& [key, epoch] : epochs_) { (void)key; ++epoch; }
        inFlight_.clear();
        retryAfter_.clear();
        aiScheduler_.clear();
#if IRRCRY_ENABLE_CSSP_SCHEDULER
        csspScheduler_.clear();
#endif
        foliage_.clear();
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
        radianceCache_.clear();
#endif
    }

    world_ = std::move(nextWorld);
    nav_ = std::move(nextNav);
    foliage_.setCellSize(manifest.config.cellSize);
    physicsStreamer_ = PhysicsChunkStreamer(manifest.config.cellSize, config_.physicsNeighbourRadius);
    manifest_ = std::move(manifest);
    navTiles_.clear();
    for (const auto& tile : manifest_->navTiles) navTiles_.insert_or_assign(tile.coord, tile);

    std::vector<VisibilityCandidate> candidates;
    candidates.reserve(manifest_->cells.size());
    for (const auto& cell : manifest_->cells)
        candidates.push_back({cell.coord, cell.center, std::max(0.0f, cell.boundsRadius)});
    visibility_.setCandidates(std::move(candidates));
    deferredLoads_.clear();
    uploadWork_.clear();
    // Keep monotonically increasing epochs so an old completion can never match a new token.
    inFlight_.clear();
    resident_.clear();
    retryAfter_.clear();
    physicsClock_.reset();
    return true;
}

OpenWorldRuntime::ResourceKey OpenWorldRuntime::makeKey(const StreamRequest& request) const {
    return {request.cell, request.lod, request.kind, request.collision, request.asset};
}

std::optional<std::filesystem::path> OpenWorldRuntime::resolveAssetPath(std::string_view path,
                                                                        std::string& error) const {
    if (path.empty()) { error = "empty asset path in world manifest"; return std::nullopt; }
    const std::filesystem::path relative{std::string(path)};
    if (relative.is_absolute() || relative.has_root_name()) {
        error = "absolute asset paths are forbidden in world manifests";
        return std::nullopt;
    }
    for (const auto& component : relative) {
        if (component == "..") {
            error = "parent traversal is forbidden in world asset paths";
            return std::nullopt;
        }
    }
    std::error_code ec;
    const auto root = std::filesystem::canonical(config_.assetRoot, ec);
    if (ec) { error = "asset root does not exist: " + core::pathToUtf8(config_.assetRoot); return std::nullopt; }
    const auto candidate = std::filesystem::canonical(root / relative, ec);
    if (ec || !std::filesystem::is_regular_file(candidate, ec)) {
        error = "asset file does not exist or is not a regular file: " + std::string(path);
        return std::nullopt;
    }
    const auto rel = candidate.lexically_relative(root);
    if (rel.empty() || rel.is_absolute() || (!rel.empty() && *rel.begin() == "..")) {
        error = "asset path escapes the configured asset root";
        return std::nullopt;
    }
    if (candidate.extension() != ".easset") {
        error = "world streaming expects cooked .easset files: " + std::string(path);
        return std::nullopt;
    }
    return candidate;
}

void OpenWorldRuntime::queueLoad(StreamRequest request) {
    const auto key = makeKey(request);
    if (resident_.contains(key) || inFlight_.contains(key)) return;
    const auto retry = retryAfter_.find(key);
    if (retry != retryAfter_.end() && currentFrame_ < retry->second) return;

    std::string error;
    const auto path = resolveAssetPath(request.asset, error);
    if (!path) {
        const auto token = ++epochs_[key];
        handleLoadFailure(request, key, token, error);
        return;
    }
    const auto token = ++epochs_[key];
    inFlight_.insert(key);
    PendingLoad pending{request, token};
    if (io_.pending() >= config_.ioCapacity || !io_.requestEAsset(*path,
            [this, request, key, token](IoResult&& result) mutable {
                onIoComplete(std::move(request), key, token, std::move(result));
            })) {
        deferredLoads_.push_back(std::move(pending));
    } else {
        ++startedThisFrame_;
    }
}

void OpenWorldRuntime::flushDeferredLoads(std::size_t budget) {
    std::size_t started = 0;
    while (!deferredLoads_.empty() && started < budget && io_.pending() < config_.ioCapacity) {
        auto pending = std::move(deferredLoads_.front());
        deferredLoads_.pop_front();
        if (!tokenCurrent(makeKey(pending.request), pending.token)) continue;
        std::string error;
        const auto path = resolveAssetPath(pending.request.asset, error);
        if (!path) {
            handleLoadFailure(pending.request, makeKey(pending.request), pending.token, error);
            continue;
        }
        const auto key = makeKey(pending.request);
        const auto request = pending.request;
        if (!io_.requestEAsset(*path, [this, request, key, token = pending.token](IoResult&& result) mutable {
                onIoComplete(std::move(request), key, token, std::move(result));
            })) {
            deferredLoads_.push_front(std::move(pending));
            break;
        }
        ++started;
        ++startedThisFrame_;
    }
}

bool OpenWorldRuntime::tokenCurrent(const ResourceKey& key, std::uint64_t token) const noexcept {
    const auto it = epochs_.find(key);
    return it != epochs_.end() && it->second == token;
}

void OpenWorldRuntime::onIoComplete(StreamRequest request, ResourceKey key,
                                    std::uint64_t token, IoResult&& result) {
    // AsyncIoRing calls this from pollCompleted(), which is deliberately the render thread.
    if (!tokenCurrent(key, token)) return;
    if (!result.error.empty() || !result.decodedAsset) {
        inFlight_.erase(key);
        handleLoadFailure(request, key, token,
            result.error.empty() ? std::string_view{"EAsset decode produced no asset"} : std::string_view{result.error});
        return;
    }
    auto asset = std::make_shared<assetfmt::Asset>(std::move(*result.decodedAsset));
    enqueueAssetUploads(std::move(request), std::move(key), token, std::move(asset));
}

void OpenWorldRuntime::enqueueAssetUploads(StreamRequest request, ResourceKey key,
                                           std::uint64_t token,
                                           std::shared_ptr<assetfmt::Asset> asset) {
    std::size_t flatIndex = 0;
    for (std::size_t chunkIndex = 0; chunkIndex < asset->chunks.size(); ++chunkIndex) {
        const auto& chunk = asset->chunks[chunkIndex];
        const auto size = chunk.bytes.size();
        if (size == 0) {
            uploadWork_.push_back({request, key, token, asset, chunkIndex, 0, 0,
                                   flatIndex == 0, false});
            ++flatIndex;
        } else {
            for (std::size_t offset = 0; offset < size; offset += config_.uploadChunkBytes) {
                const auto count = std::min(config_.uploadChunkBytes, size - offset);
                uploadWork_.push_back({request, key, token, asset, chunkIndex, offset, count,
                                       flatIndex == 0, false});
                ++flatIndex;
            }
        }
    }
    if (asset->chunks.empty()) {
        uploadWork_.push_back({request, key, token, asset, 0, 0, 0, true, true});
    } else if (!uploadWork_.empty()) {
        // Mark only the last segment belonging to this asset as terminal.
        for (auto it = uploadWork_.rbegin(); it != uploadWork_.rend(); ++it) {
            if (it->token == token && it->key == key) { it->last = true; break; }
        }
    }
}

void OpenWorldRuntime::pumpUploadQueue(std::size_t maxTasks) {
    std::size_t queued = 0;
    while (!uploadWork_.empty() && queued < maxTasks && uploadBudget_.queued() < config_.maxUploadTasksQueued) {
        auto work = std::move(uploadWork_.front());
        uploadWork_.pop_front();
        const auto dataBytes = work.byteCount;
        uploadBudget_.enqueue(dataBytes, [this, work = std::move(work)]() mutable {
            if (!tokenCurrent(work.key, work.token)) return;
            std::string error;
            if (work.first && backend_.beginAsset &&
                !backend_.beginAsset(work.request, *work.asset, error)) {
                handleLoadFailure(work.request, work.key, work.token,
                    error.empty() ? std::string_view{"backend rejected asset begin"} : std::string_view{error});
                return;
            }
            if (work.byteCount > 0 && backend_.uploadAssetChunk) {
                const auto& bytes = work.asset->chunks[work.chunkIndex].bytes;
                const auto span = std::span<const std::byte>(bytes.data() + work.byteOffset, work.byteCount);
                if (!backend_.uploadAssetChunk(work.request, *work.asset, work.chunkIndex,
                                               work.byteOffset, span, error)) {
                    handleLoadFailure(work.request, work.key, work.token,
                        error.empty() ? std::string_view{"backend rejected asset upload chunk"} : std::string_view{error});
                    return;
                }
            }
            if (work.last) {
                bool registered = true;
                if (work.request.kind == StreamResourceKind::Collision && backend_.registerCollisionAsset)
                    registered = backend_.registerCollisionAsset(work.request, *work.asset, error);
                else if (work.request.kind == StreamResourceKind::NavigationTile && backend_.registerNavigationTile)
                    registered = backend_.registerNavigationTile(work.request, *work.asset, error);
                if (!registered) {
                    handleLoadFailure(work.request, work.key, work.token,
                        error.empty() ? std::string_view{"backend rejected streamed world data"} : std::string_view{error});
                    return;
                }
                if (backend_.finishAsset && !backend_.finishAsset(work.request, *work.asset, error)) {
                    // Roll back a just-registered physics/nav payload if generic finalization fails.
                    if (work.request.kind == StreamResourceKind::Collision && backend_.unregisterCollisionAsset)
                        backend_.unregisterCollisionAsset(work.request);
                    if (work.request.kind == StreamResourceKind::NavigationTile && backend_.unregisterNavigationTile)
                        backend_.unregisterNavigationTile(work.request);
                    handleLoadFailure(work.request, work.key, work.token,
                        error.empty() ? std::string_view{"backend rejected asset finalization"} : std::string_view{error});
                    return;
                }
                resident_.insert(work.key);
                inFlight_.erase(work.key);
                retryAfter_.erase(work.key);
                ++finishedThisFrame_;
            }
        });
        ++queued;
    }
}

void OpenWorldRuntime::handleLoadFailure(const StreamRequest& request, const ResourceKey& key,
                                         std::uint64_t token, std::string_view error) {
    if (!tokenCurrent(key, token)) return;
    ++epochs_[key]; // Cancels already queued upload pieces for this generation.
    inFlight_.erase(key);
    resident_.erase(key);
    retryAfter_[key] = currentFrame_ + config_.retryDelayFrames;
    if (world_ && request.kind != StreamResourceKind::NavigationTile)
        world_->invalidateResidency(request.cell, request.kind);
    if (nav_ && request.kind == StreamResourceKind::NavigationTile)
        nav_->invalidate(request.cell);
    ++failedThisFrame_;
    report(request, error);
}

void OpenWorldRuntime::unload(const StreamRequest& request) {
    const auto key = makeKey(request);
    ++epochs_[key];
    inFlight_.erase(key);
    resident_.erase(key);
    std::erase_if(deferredLoads_, [&](const PendingLoad& pending) { return makeKey(pending.request) == key; });
    if (request.kind == StreamResourceKind::Collision && backend_.unregisterCollisionAsset)
        backend_.unregisterCollisionAsset(request);
    if (request.kind == StreamResourceKind::NavigationTile && backend_.unregisterNavigationTile)
        backend_.unregisterNavigationTile(request);
    if (backend_.unloadAsset) backend_.unloadAsset(request);
}

void OpenWorldRuntime::report(const StreamRequest& request, std::string_view error) const noexcept {
    if (!backend_.reportError) return;
    try { backend_.reportError(request, error); } catch (...) { /* reporting must not break streaming */ }
}

OpenWorldFrameStats OpenWorldRuntime::tick(const OpenWorldFrameInput& input) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Streaming.OpenWorld.Tick");
    requireRenderThread();
    if (stopped_) throw std::logic_error("OpenWorldRuntime has been shut down");
    if (!world_ || !nav_) throw std::logic_error("OpenWorldRuntime requires a valid world manifest before tick()");
    // Rotate frame-local scratch storage before any backend callback can allocate from it.
    (void)frameArena_.beginFrame();

    currentFrame_ = input.frameIndex;
    startedThisFrame_ = finishedThisFrame_ = failedThisFrame_ = 0;
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
    radianceCache_.prune(input.frameIndex);
#endif
    OpenWorldFrameStats stats;

    auto worldPlan = world_->update(input.camera, input.frameIndex, input.cellEvaluations);
    stats.cellsEvaluated = worldPlan.cellsEvaluated;
    stats.visibleCells = worldPlan.visible.size();
    for (const auto& request : worldPlan.unload) unload(request);
    for (auto& request : worldPlan.load) queueLoad(std::move(request));

    const auto navPlan = nav_->update(input.playerCell);
    for (const auto& tile : navPlan.unload) {
        StreamRequest request{tile.coord, 5, tile.asset, tile.estimatedBytes, false, StreamResourceKind::NavigationTile};
        unload(request);
    }
    for (const auto& tile : navPlan.load) {
        StreamRequest request{tile.coord, 5, tile.asset, tile.estimatedBytes, false, StreamResourceKind::NavigationTile};
        queueLoad(std::move(request));
    }

    for (const auto& change : physicsStreamer_.update(input.playerCell)) {
        if (backend_.setPhysicsCellActive) backend_.setPhysicsCellActive(change.cell, change.activate);
    }

    aiScheduler_.collectDue(input.camera, input.frameIndex, dueAiScratch_);
    stats.aiAgents = aiScheduler_.size();
    stats.aiTicks = dueAiScratch_.size();
    if (backend_.dispatchAiTicks && !dueAiScratch_.empty()) backend_.dispatchAiTicks(dueAiScratch_);
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    csspScheduler_.collectDue(input.frameIndex, dueCsspScratch_);
    stats.csspTicks = dueCsspScratch_.size();
    if (backend_.dispatchCsspTicks && !dueCsspScratch_.empty()) backend_.dispatchCsspTicks(dueCsspScratch_);
    auto promotions = csspScheduler_.consumePromotions();
    stats.csspPromotions = promotions.size();
    if (backend_.stridePromoted) for (const auto& event : promotions) backend_.stridePromoted(event);
#endif

    stats.physicsStep = physicsClock_.advance(input.deltaSeconds);
    if (backend_.stepPhysics) {
        const auto fixedStep = physicsClock_.stepSeconds();
        for (std::uint32_t step = 0; step < stats.physicsStep.steps; ++step)
            backend_.stepPhysics(fixedStep);
    }

    visibility_.evaluate(input.camera, config_.visibilityProjectionScale,
                         config_.minimumFeaturePixels, config_.visibilityEvaluationsPerFrame,
                         visibilityScratch_);
    stats.visibilityEvaluated = visibilityScratch_.size();
    if (backend_.updateVisibility && !visibilityScratch_.empty()) backend_.updateVisibility(visibilityScratch_);

    if (backend_.submitFoliageBatches) {
        foliage_.buildBatches(input.camera, foliageScratch_);
        stats.foliageBatches = foliageScratch_.size();
        backend_.submitFoliageBatches(foliageScratch_);
    }
    if (backend_.collectRenderItems && backend_.submitSortedRenderItems) {
        renderItemsScratch_.clear();
        backend_.collectRenderItems(renderItemsScratch_);
        graphics::sortDrawItems(renderItemsScratch_);
        backend_.submitSortedRenderItems(renderItemsScratch_);
    }

    stats.ioCompleted = io_.pollCompleted(config_.maxIoCompletionsPerFrame);
    flushDeferredLoads(config_.maxRequestsPerFrame);
    pumpUploadQueue(config_.maxUploadTasksQueued);
    stats.uploads = uploadBudget_.processFrame();
    // Refill only after processing so the upload queue stays bounded over frame boundaries.
    pumpUploadQueue(config_.maxUploadTasksQueued > uploadBudget_.queued()
        ? config_.maxUploadTasksQueued - uploadBudget_.queued() : 0);

    stats.requestsDeferred = deferredLoads_.size();
    stats.assetsStarted = startedThisFrame_;
    stats.assetsFinished = finishedThisFrame_;
    stats.assetsFailed = failedThisFrame_;
    stats.uploadTasksQueued = uploadBudget_.queued() + uploadWork_.size();
    stats.activePhysicsCells = physicsStreamer_.activeCount();
    stats.activeNavTiles = nav_->residentCount();
    return stats;
}

std::size_t OpenWorldRuntime::pendingUploads() const noexcept {
    return uploadBudget_.queued() + uploadWork_.size();
}

void OpenWorldRuntime::shutdown() noexcept {
    if (stopped_) return;
    stopped_ = true;
    io_.shutdown();
    if (std::this_thread::get_id() == renderThread_) {
        std::vector<ResourceKey> active(resident_.begin(), resident_.end());
        for (const auto& key : active) {
            StreamRequest request{key.cell, key.lod, key.asset, 0, key.collision, key.kind};
            try { unload(request); } catch (...) {}
        }
        for (const auto& change : physicsStreamer_.clear()) {
            try { if (backend_.setPhysicsCellActive) backend_.setPhysicsCellActive(change.cell, false); } catch (...) {}
        }
    }
    deferredLoads_.clear();
    uploadWork_.clear();
    uploadBudget_.clear();
    resident_.clear();
    inFlight_.clear();
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    csspScheduler_.clear();
    dueCsspScratch_.clear();
#endif
#if IRRCRY_ENABLE_INSTANT_RADIANCE_CACHE
    radianceCache_.clear();
#endif
}

} // namespace irrcry::streaming
