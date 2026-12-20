#include "streaming/WorldStreaming.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace irrcry::streaming {
std::size_t CellCoordHash::operator()(CellCoord c) const noexcept {
    const auto a = static_cast<std::uint32_t>(c.x), b = static_cast<std::uint32_t>(c.z);
    std::uint64_t h = (static_cast<std::uint64_t>(a) << 32u) | b;
    h ^= h >> 30u; h *= 0xbf58476d1ce4e5b9ull; h ^= h >> 27u; h *= 0x94d049bb133111ebull; h ^= h >> 31u;
    return static_cast<std::size_t>(h);
}
WorldStreamer::WorldStreamer(WorldStreamingConfig c) : config_(c) {
    if (!std::isfinite(config_.cellSize) || config_.cellSize <= 0.0f) config_.cellSize = 128.0f;
    if (!std::isfinite(config_.loadRadius) || config_.loadRadius <= 0.0f) config_.loadRadius = 6.0f * config_.cellSize;
    config_.loadRadius = std::max(config_.loadRadius, config_.cellSize);
    if (!std::isfinite(config_.unloadRadius)) config_.unloadRadius = config_.loadRadius + config_.cellSize;
    config_.unloadRadius = std::max(config_.unloadRadius, config_.loadRadius);
    if (!std::isfinite(config_.lod0Distance) || config_.lod0Distance < 0.0f) config_.lod0Distance = 80.0f;
    if (!std::isfinite(config_.lod1Distance) || config_.lod1Distance < config_.lod0Distance)
        config_.lod1Distance = std::max(220.0f, config_.lod0Distance);
    if (!std::isfinite(config_.lod2Distance) || config_.lod2Distance < config_.lod1Distance)
        config_.lod2Distance = std::max(480.0f, config_.lod1Distance);
    if (!std::isfinite(config_.hysteresis) || config_.hysteresis < 0.0f) config_.hysteresis = 24.0f;
    config_.evaluationsPerFrame = std::max<std::size_t>(config_.evaluationsPerFrame, 1);
    config_.maxCachedCells = std::max<std::size_t>(config_.maxCachedCells, 1);
}
bool WorldStreamer::addCell(WorldCell cell) {
    if (!std::isfinite(cell.center.x) || !std::isfinite(cell.center.y) || !std::isfinite(cell.center.z) ||
        !std::isfinite(cell.boundsRadius) || cell.boundsRadius < 0.0f ||
        (cell.lods.empty() && cell.hlodProxy.empty())) return false;
    for (const auto& lod : cell.lods) {
        if (lod.lod > 3 || lod.asset.empty()) return false;
    }
    std::sort(cell.lods.begin(), cell.lods.end(), [](const auto& a, const auto& b) { return a.lod < b.lod; });
    if (std::adjacent_find(cell.lods.begin(), cell.lods.end(),
        [](const auto& a, const auto& b) { return a.lod == b.lod; }) != cell.lods.end()) return false;
    const auto coord = cell.coord;
    if (const auto state = residency_.find(coord); state != residency_.end() &&
        (state->second.currentLod >= 0 || state->second.collisionResident ||
         state->second.hlodProxyRequested || state->second.billboardAtlasRequested)) return false;
    auto [it, inserted] = cells_.insert_or_assign(coord, std::move(cell));
    if (inserted) evaluationOrder_.push_back(coord);
    return true;
}
bool WorldStreamer::removeCell(CellCoord coord) {
    if (const auto state = residency_.find(coord); state != residency_.end() &&
        (state->second.currentLod >= 0 || state->second.collisionResident ||
         state->second.hlodProxyRequested || state->second.billboardAtlasRequested))
        return false; // A caller must first consume the unload plan; never orphan backend resources.
    if (cells_.erase(coord) == 0) return false;
    std::erase(evaluationOrder_, coord); residency_.erase(coord);
    if (cursor_ > evaluationOrder_.size()) cursor_ = 0;
    return true;
}
const WorldCell* WorldStreamer::findCell(CellCoord coord) const noexcept { auto i = cells_.find(coord); return i == cells_.end() ? nullptr : &i->second; }
float WorldStreamer::distance(Vec3 a, Vec3 b) noexcept { const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z; return std::sqrt(x*x+y*y+z*z); }
int WorldStreamer::chooseLod(float d, int current) const noexcept {
    const float h = config_.hysteresis;
    if (current == 0 && d < config_.lod0Distance + h) return 0;
    if (current == 1 && d >= config_.lod0Distance - h && d < config_.lod1Distance + h) return 1;
    if (current == 2 && d >= config_.lod1Distance - h && d < config_.lod2Distance + h) return 2;
    if (current >= 3 && d >= config_.lod2Distance - h && d <= config_.unloadRadius + h) return 3;
    if (d < config_.lod0Distance) return 0;
    if (d < config_.lod1Distance) return 1;
    if (d < config_.lod2Distance) return 2;
    return 3;
}
void WorldStreamer::appendUnload(StreamPlan& plan, const WorldCell& cell, CellResidency& state) {
    if (state.hlodProxyRequested && !cell.hlodProxy.empty()) {
        plan.unload.push_back({cell.coord, 4, cell.hlodProxy, 0, false, StreamResourceKind::HlodProxy});
    } else if (state.currentLod >= 0 && state.currentLod != 4) {
        const auto it = std::find_if(cell.lods.begin(), cell.lods.end(), [&](const LodResource& r) { return r.lod == state.currentLod; });
        if (it != cell.lods.end()) plan.unload.push_back({cell.coord, state.currentLod, it->asset, it->estimatedBytes, false});
    }
    if (state.billboardAtlasRequested && !cell.billboardAtlas.empty()) {
        plan.unload.push_back({cell.coord, 4, cell.billboardAtlas, 0, false, StreamResourceKind::BillboardAtlas});
    }
    if (state.collisionResident) {
        const auto it = std::find_if(cell.lods.begin(), cell.lods.end(), [](const LodResource& r) { return r.hasCollision; });
        if (it != cell.lods.end()) plan.unload.push_back({cell.coord, it->lod, it->asset, it->estimatedBytes, true, StreamResourceKind::Collision});
    }
    state.currentLod = -1;
    state.collisionResident = false;
    state.hlodProxyRequested = false;
    state.billboardAtlasRequested = false;
}
StreamPlan WorldStreamer::update(Vec3 camera, std::uint64_t frame, std::size_t budget) {
    StreamPlan plan;
    if (!std::isfinite(camera.x) || !std::isfinite(camera.y) || !std::isfinite(camera.z) || evaluationOrder_.empty()) return plan;
    if (budget == 0) budget = config_.evaluationsPerFrame;
    const auto n = std::min(budget, evaluationOrder_.size());
    for (std::size_t i = 0; i < n; ++i) {
        if (cursor_ >= evaluationOrder_.size()) cursor_ = 0;
        const auto coord = evaluationOrder_[cursor_++];
        const auto cellIt = cells_.find(coord); if (cellIt == cells_.end()) continue;
        const auto& cell = cellIt->second;
        auto& state = residency_[coord];
        const float d = std::max(0.0f, distance(camera, cell.center) - cell.boundsRadius);
        ++plan.cellsEvaluated;
        if (d > config_.unloadRadius) {
            if ((state.currentLod >= 0 || state.collisionResident || state.hlodProxyRequested || state.billboardAtlasRequested) &&
                frame > state.lastTouchedFrame + config_.cacheLifetimeFrames) appendUnload(plan, cell, state);
            continue;
        }
        if (d > config_.loadRadius && state.currentLod < 0) continue;
        state.lastTouchedFrame = frame;
        plan.visible.push_back(coord);
        int desired = chooseLod(d, state.currentLod);
        if (desired >= 2 && !cell.hlodProxy.empty()) desired = 4; // HLOD proxy sentinel
        if (desired != 4 && !cell.lods.empty()) {
            auto selected = std::find_if(cell.lods.begin(), cell.lods.end(),
                [&](const LodResource& resource) { return static_cast<int>(resource.lod) >= desired; });
            if (selected == cell.lods.end()) selected = std::prev(cell.lods.end());
            desired = static_cast<int>(selected->lod);
        }
        const bool lodChanged = desired != state.currentLod;
        if (lodChanged) {
            if (state.hlodProxyRequested && !cell.hlodProxy.empty()) {
                plan.unload.push_back({coord, 4, cell.hlodProxy, 0, false, StreamResourceKind::HlodProxy});
                state.hlodProxyRequested = false;
            } else if (state.currentLod >= 0 && state.currentLod != 4) {
                const auto old = std::find_if(cell.lods.begin(), cell.lods.end(), [&](const LodResource& r){return r.lod==state.currentLod;});
                if (old != cell.lods.end()) plan.unload.push_back({coord, old->lod, old->asset, old->estimatedBytes, false, StreamResourceKind::WorldLod});
            }
            if (state.billboardAtlasRequested && !cell.billboardAtlas.empty()) {
                plan.unload.push_back({coord, 4, cell.billboardAtlas, 0, false, StreamResourceKind::BillboardAtlas});
                state.billboardAtlasRequested = false;
            }
            state.currentLod = desired;
            if (desired != 4) {
                const auto lod = std::find_if(cell.lods.begin(), cell.lods.end(), [&](const LodResource& r){return static_cast<int>(r.lod)==desired;});
                if (lod != cell.lods.end()) {
                    state.currentLod = static_cast<int>(lod->lod);
                    plan.load.push_back({coord, static_cast<int>(lod->lod), lod->asset, lod->estimatedBytes, false, StreamResourceKind::WorldLod});
                } else state.currentLod = -1;
            }
        } else if (desired >= 0 && desired != 4 && state.currentLod == -1) {
            // A failed WorldLod request is retried below after invalidation.
            const auto lod = std::find_if(cell.lods.begin(), cell.lods.end(), [&](const LodResource& r){return r.lod==desired;});
            if (lod != cell.lods.end()) {
                state.currentLod = desired;
                plan.load.push_back({coord, desired, lod->asset, lod->estimatedBytes, false, StreamResourceKind::WorldLod});
            }
        }
        if (state.currentLod == 4) {
            if (!cell.hlodProxy.empty() && !state.hlodProxyRequested) {
                plan.load.push_back({coord,4,cell.hlodProxy,0,false,StreamResourceKind::HlodProxy});
                state.hlodProxyRequested = true;
            }
            if (!cell.billboardAtlas.empty() && !state.billboardAtlasRequested) {
                plan.load.push_back({coord,4,cell.billboardAtlas,0,false,StreamResourceKind::BillboardAtlas});
                state.billboardAtlasRequested = true;
            }
        }
        // Collision is streamed independently from visual LOD and only around the player.
        const auto collision = std::find_if(cell.lods.begin(), cell.lods.end(), [](const LodResource& r){return r.hasCollision;});
        const bool wantCollision = collision != cell.lods.end() && d <= config_.loadRadius * 0.5f;
        if (wantCollision && !state.collisionResident) {
            plan.load.push_back({coord,collision->lod,collision->asset,collision->estimatedBytes,true,StreamResourceKind::Collision});
            state.collisionResident = true;
        } else if (!wantCollision && state.collisionResident) {
            plan.unload.push_back({coord,collision->lod,collision->asset,collision->estimatedBytes,true,StreamResourceKind::Collision});
            state.collisionResident = false;
        }
    }
    enforceCacheLimit(plan, frame);
    return plan;
}
void WorldStreamer::enforceCacheLimit(StreamPlan& plan, std::uint64_t frame) {
    (void)frame; // Expiry is handled by the unload-radius path; this is a hard memory cap.
    auto resident = residentCellCount();
    if (resident <= config_.maxCachedCells) return;
    std::vector<std::pair<CellCoord,CellResidency*>> candidates;
    candidates.reserve(resident);
    for (auto& [coord,state] : residency_)
        if (state.currentLod >= 0 || state.collisionResident || state.hlodProxyRequested || state.billboardAtlasRequested)
            candidates.emplace_back(coord,&state);
    std::sort(candidates.begin(),candidates.end(),[](auto a,auto b){return a.second->lastTouchedFrame < b.second->lastTouchedFrame;});
    for (auto [coord,state] : candidates) {
        if (resident <= config_.maxCachedCells) break;
        if (auto c=cells_.find(coord); c!=cells_.end()) appendUnload(plan,c->second,*state);
        --resident;
    }
}
std::optional<CellResidency> WorldStreamer::residency(CellCoord c) const { auto i=residency_.find(c); if(i==residency_.end())return{};return i->second; }
void WorldStreamer::invalidateResidency(CellCoord c) noexcept {
    auto it = residency_.find(c);
    if (it == residency_.end()) return;
    it->second.currentLod = -1;
    it->second.collisionResident = false;
    it->second.hlodProxyRequested = false;
    it->second.billboardAtlasRequested = false;
    it->second.lastTouchedFrame = 0;
}
void WorldStreamer::invalidateResidency(CellCoord c, StreamResourceKind kind) noexcept {
    auto it = residency_.find(c);
    if (it == residency_.end()) return;
    auto& state = it->second;
    switch (kind) {
    case StreamResourceKind::WorldLod: state.currentLod = -1; break;
    case StreamResourceKind::HlodProxy: state.hlodProxyRequested = false; break;
    case StreamResourceKind::BillboardAtlas: state.billboardAtlasRequested = false; break;
    case StreamResourceKind::Collision: state.collisionResident = false; break;
    case StreamResourceKind::NavigationTile: break;
    }
    state.lastTouchedFrame = 0;
}
std::size_t WorldStreamer::residentCellCount() const noexcept {
    std::size_t count = 0;
    for (const auto& [coord, state] : residency_) {
        (void)coord;
        if (state.currentLod >= 0 || state.collisionResident || state.hlodProxyRequested || state.billboardAtlasRequested)
            ++count;
    }
    return count;
}
void TimeSlicedVisibility::setCandidates(std::vector<VisibilityCandidate> c) { candidates_=std::move(c);cursor_=0; }
std::vector<VisibilityResult> TimeSlicedVisibility::evaluate(Vec3 camera, float scale,
                                                              float minPixels, std::size_t maxCount) {
    std::vector<VisibilityResult> output;
    evaluate(camera, scale, minPixels, maxCount, output);
    return output;
}
void TimeSlicedVisibility::evaluate(Vec3 camera, float scale, float minPixels,
                                   std::size_t maxCount, std::vector<VisibilityResult>& output) {
    output.clear();
    if (!std::isfinite(camera.x) || !std::isfinite(camera.y) || !std::isfinite(camera.z) ||
        !std::isfinite(scale) || !std::isfinite(minPixels) || candidates_.empty() || maxCount == 0) return;
    if (cursor_ >= candidates_.size()) cursor_ = 0; // Start the next sweep on the next frame/call.
    const auto count = std::min(maxCount, candidates_.size() - cursor_);
    output.reserve(std::max(output.capacity(), count));
    for (std::size_t i = 0; i < count; ++i) {
        const auto& candidate = candidates_[cursor_++];
        const float dx = candidate.center.x - camera.x;
        const float dy = candidate.center.y - camera.y;
        const float dz = candidate.center.z - camera.z;
        const float d = std::max(std::sqrt(dx*dx + dy*dy + dz*dz), 0.001f);
        const float px = std::max(0.0f, scale * candidate.radius / d);
        output.push_back({candidate.cell, d, px, px >= minPixels});
    }
}
NavMeshTileStreamer::NavMeshTileStreamer(int activeRadius) : radius_(std::clamp(activeRadius, 0, 64)) {}
bool NavMeshTileStreamer::setTiles(std::vector<NavMeshTile> tiles) {
    std::unordered_map<CellCoord, NavMeshTile, CellCoordHash> next;
    next.reserve(tiles.size());
    for (auto& tile : tiles) {
        if (tile.asset.empty()) return false;
        if (!next.emplace(tile.coord, std::move(tile)).second) return false;
    }
    tiles_ = std::move(next);
    return true;
}
NavTilePlan NavMeshTileStreamer::update(CellCoord playerTile) {
    NavTilePlan plan;
    std::unordered_set<CellCoord, CellCoordHash> desired;
    const auto side = static_cast<std::size_t>(radius_ * 2 + 1);
    desired.reserve(side * side);
    for (int z = -radius_; z <= radius_; ++z) {
        for (int x = -radius_; x <= radius_; ++x) {
            const auto cx = static_cast<std::int64_t>(playerTile.x) + x;
            const auto cz = static_cast<std::int64_t>(playerTile.z) + z;
            if (cx < std::numeric_limits<std::int32_t>::min() || cx > std::numeric_limits<std::int32_t>::max() ||
                cz < std::numeric_limits<std::int32_t>::min() || cz > std::numeric_limits<std::int32_t>::max()) continue;
            const CellCoord coord{static_cast<std::int32_t>(cx), static_cast<std::int32_t>(cz)};
            if (tiles_.contains(coord)) desired.insert(coord);
        }
    }
    for (const auto& coord : desired) {
        if (!resident_.contains(coord)) {
            const auto found = tiles_.find(coord);
            plan.load.push_back(found->second);
            resident_.emplace(coord, found->second);
        }
    }
    for (auto it = resident_.begin(); it != resident_.end();) {
        if (!desired.contains(it->first)) {
            plan.unload.push_back(it->second);
            it = resident_.erase(it);
        } else {
            ++it;
        }
    }
    return plan;
}
bool NavMeshTileStreamer::isResident(CellCoord tile) const noexcept {
    return resident_.contains(tile);
}
void NavMeshTileStreamer::invalidate(CellCoord tile) noexcept { resident_.erase(tile); }

} // namespace irrcry::streaming
