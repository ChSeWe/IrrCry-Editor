#include "runtime/AITickScheduler.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace irrcry::runtime {
namespace {

bool finite(streaming::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float distance(streaming::Vec3 a, streaming::Vec3 b) noexcept {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    const float z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

std::int32_t bucket(float value, float size) noexcept {
    const double result = std::floor(static_cast<double>(value) / static_cast<double>(size));
    if (result < std::numeric_limits<std::int32_t>::min()) return std::numeric_limits<std::int32_t>::min();
    if (result > std::numeric_limits<std::int32_t>::max()) return std::numeric_limits<std::int32_t>::max();
    return static_cast<std::int32_t>(result);
}

} // namespace

AITickScheduler::AITickScheduler(AITickConfig config) : config_(config) {
    if (!std::isfinite(config_.nearDistance) || config_.nearDistance < 0.0f) config_.nearDistance = 35.0f;
    if (!std::isfinite(config_.mediumDistance) || config_.mediumDistance < config_.nearDistance)
        config_.mediumDistance = std::max(120.0f, config_.nearDistance);
    if (!std::isfinite(config_.farDistance) || config_.farDistance < config_.mediumDistance)
        config_.farDistance = std::max(320.0f, config_.mediumDistance);
    config_.simulationHz = std::max(config_.simulationHz, 1u);
    config_.nearHz = std::clamp(config_.nearHz, 1u, config_.simulationHz);
    config_.mediumHz = std::clamp(config_.mediumHz, 1u, config_.simulationHz);
    config_.farHz = std::clamp(config_.farHz, 1u, config_.simulationHz);
    spatialCellSize_ = std::max(config_.farDistance, 1.0f);
}

streaming::CellCoord AITickScheduler::cellFor(streaming::Vec3 position) const noexcept {
    return {bucket(position.x, spatialCellSize_), bucket(position.z, spatialCellSize_)};
}

AITickLod AITickScheduler::classify(float value) const noexcept {
    if (value <= config_.nearDistance) return AITickLod::Near;
    if (value <= config_.mediumDistance) return AITickLod::Medium;
    if (value <= config_.farDistance) return AITickLod::Far;
    return AITickLod::Dormant;
}

std::uint32_t AITickScheduler::interval(AITickLod lod) const noexcept {
    std::uint32_t requested = 1;
    switch (lod) {
    case AITickLod::Near: requested = config_.nearHz; break;
    case AITickLod::Medium: requested = config_.mediumHz; break;
    case AITickLod::Far: requested = config_.farHz; break;
    case AITickLod::Dormant: return std::numeric_limits<std::uint32_t>::max();
    }
    return std::max(1u, (config_.simulationHz + requested - 1u) / requested);
}

void AITickScheduler::upsert(std::uint64_t id, streaming::Vec3 position) {
    if (!finite(position)) return;
    auto [it, inserted] = agents_.try_emplace(id);
    auto& agent = it->second;
    if (!inserted && !(agent.spatialCell == cellFor(position))) {
        if (auto old = spatialIndex_.find(agent.spatialCell); old != spatialIndex_.end()) {
            old->second.erase(id);
            if (old->second.empty()) spatialIndex_.erase(old);
        }
    }
    agent.id = id;
    agent.position = position;
    agent.spatialCell = cellFor(position);
    spatialIndex_[agent.spatialCell].insert(id);
    if (inserted) agent.nextTickFrame = std::numeric_limits<std::uint64_t>::max();
}

bool AITickScheduler::remove(std::uint64_t id) {
    const auto it = agents_.find(id);
    if (it == agents_.end()) return false;
    if (auto bucketIt = spatialIndex_.find(it->second.spatialCell); bucketIt != spatialIndex_.end()) {
        bucketIt->second.erase(id);
        if (bucketIt->second.empty()) spatialIndex_.erase(bucketIt);
    }
    active_.erase(id);
    agents_.erase(it);
    return true;
}

std::vector<std::uint64_t> AITickScheduler::collectDue(streaming::Vec3 player,
                                                       std::uint64_t frame) {
    std::vector<std::uint64_t> due;
    collectDue(player, frame, due);
    return due;
}

void AITickScheduler::collectDue(streaming::Vec3 player, std::uint64_t frame,
                                 std::vector<std::uint64_t>& due) {
    due.clear();
    if (!finite(player)) {
        for (const auto id : active_) {
            if (const auto agent = agents_.find(id); agent != agents_.end()) {
                agent->second.lod = AITickLod::Dormant;
                agent->second.intervalFrames = std::numeric_limits<std::uint32_t>::max();
                agent->second.nextTickFrame = std::numeric_limits<std::uint64_t>::max();
            }
        }
        active_.clear();
        return;
    }

    candidateScratch_.clear();
    const auto playerCell = cellFor(player);
    for (std::int64_t dz = -1; dz <= 1; ++dz) {
        for (std::int64_t dx = -1; dx <= 1; ++dx) {
            const auto x = static_cast<std::int64_t>(playerCell.x) + dx;
            const auto z = static_cast<std::int64_t>(playerCell.z) + dz;
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max() ||
                z < std::numeric_limits<std::int32_t>::min() || z > std::numeric_limits<std::int32_t>::max()) continue;
            const streaming::CellCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            if (const auto bucketIt = spatialIndex_.find(coord); bucketIt != spatialIndex_.end())
                candidateScratch_.insert(candidateScratch_.end(), bucketIt->second.begin(), bucketIt->second.end());
        }
    }
    std::sort(candidateScratch_.begin(), candidateScratch_.end());
    candidateScratch_.erase(std::unique(candidateScratch_.begin(), candidateScratch_.end()), candidateScratch_.end());

    // Previously active agents that have crossed beyond the queried XZ window become
    // dormant without scanning every far-away agent in the entire world.
    for (auto it = active_.begin(); it != active_.end();) {
        if (std::binary_search(candidateScratch_.begin(), candidateScratch_.end(), *it)) { ++it; continue; }
        if (const auto agent = agents_.find(*it); agent != agents_.end()) {
            agent->second.lod = AITickLod::Dormant;
            agent->second.intervalFrames = std::numeric_limits<std::uint32_t>::max();
            agent->second.nextTickFrame = std::numeric_limits<std::uint64_t>::max();
        }
        it = active_.erase(it);
    }

    due.reserve(std::max(due.capacity(), candidateScratch_.size() / 2u + 1u));
    for (const auto id : candidateScratch_) {
        const auto found = agents_.find(id);
        if (found == agents_.end()) continue;
        auto& agent = found->second;
        const auto level = classify(distance(player, agent.position));
        const auto newInterval = interval(level);
        if (level != agent.lod || newInterval != agent.intervalFrames) {
            agent.lod = level;
            agent.intervalFrames = newInterval;
            agent.nextTickFrame = level == AITickLod::Dormant
                ? std::numeric_limits<std::uint64_t>::max()
                : frame + (id % std::max(newInterval, 1u));
        }
        if (level == AITickLod::Dormant) {
            active_.erase(id);
            continue;
        }
        active_.insert(id);
        if (frame >= agent.nextTickFrame) {
            due.push_back(id);
            agent.nextTickFrame = frame + newInterval;
        }
    }
}

const AIAgentState* AITickScheduler::find(std::uint64_t id) const noexcept {
    const auto it = agents_.find(id);
    return it == agents_.end() ? nullptr : &it->second;
}

} // namespace irrcry::runtime
