#include "streaming/PhysicsStreaming.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>
namespace irrcry::streaming {
PhysicsChunkStreamer::PhysicsChunkStreamer(float size,int radius)
    : cellSize_(std::isfinite(size) && size > 0.0f ? size : 128.0f), radius_(std::clamp(radius,0,8)) {}
CellCoord PhysicsChunkStreamer::worldToCell(Vec3 p) const noexcept {
    const auto toCoord = [this](float value) {
        if (!std::isfinite(value)) return std::int32_t{0};
        const double cell = std::floor(static_cast<double>(value) / static_cast<double>(cellSize_));
        return static_cast<std::int32_t>(std::clamp(cell,
            static_cast<double>(std::numeric_limits<std::int32_t>::min()),
            static_cast<double>(std::numeric_limits<std::int32_t>::max())));
    };
    return {toCoord(p.x), toCoord(p.z)};
}
std::vector<PhysicsCellChange> PhysicsChunkStreamer::updateWorldPosition(Vec3 p) { return update(worldToCell(p)); }
std::vector<PhysicsCellChange> PhysicsChunkStreamer::clear() {
    std::vector<PhysicsCellChange> changes;
    changes.reserve(active_.size());
    for (const auto& cell : active_) changes.push_back({cell, false});
    active_.clear();
    return changes;
}
std::vector<PhysicsCellChange> PhysicsChunkStreamer::update(CellCoord player) {
    std::unordered_set<CellCoord, CellCoordHash> desired;
    const auto clampCoord = [](std::int64_t value) {
        return static_cast<std::int32_t>(std::clamp(value,
            static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::min()),
            static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max())));
    };
    const auto side = static_cast<std::size_t>(radius_ * 2 + 1);
    desired.reserve(side * side);
    for (int z = -radius_; z <= radius_; ++z)
        for (int x = -radius_; x <= radius_; ++x)
            desired.insert({clampCoord(static_cast<std::int64_t>(player.x) + x),
                            clampCoord(static_cast<std::int64_t>(player.z) + z)});
    std::vector<PhysicsCellChange> changes;
    changes.reserve(desired.size() + active_.size());
    for (const auto& cell : desired) if (!active_.contains(cell)) changes.push_back({cell, true});
    for (const auto& cell : active_) if (!desired.contains(cell)) changes.push_back({cell, false});
    active_ = std::move(desired);
    return changes;
}
bool PhysicsChunkStreamer::isActive(CellCoord c)const noexcept{return active_.contains(c);}
FixedStepClock::FixedStepClock(double step,std::uint32_t max,double maxDelta):step_(step),maxSubsteps_(max),maxFrameDelta_(maxDelta){if(!(step_>0.0)||maxSubsteps_==0||!(maxFrameDelta_>0.0))throw std::invalid_argument("invalid fixed-step clock configuration");}
FixedStepResult FixedStepClock::advance(double delta){if(!std::isfinite(delta)||delta<0.0)delta=0.0;FixedStepResult r;const double clamped=std::min(delta,maxFrameDelta_);r.droppedSeconds=delta-clamped;accumulator_+=clamped;const auto available=static_cast<std::uint32_t>(std::min<double>(std::floor(accumulator_/step_),static_cast<double>(UINT32_MAX)));r.steps=std::min(available,maxSubsteps_);accumulator_-=static_cast<double>(r.steps)*step_;if(available>maxSubsteps_){const double dropped=(static_cast<double>(available-maxSubsteps_))*step_;r.droppedSeconds+=dropped;accumulator_=std::fmod(accumulator_,step_);}r.accumulatorSeconds=accumulator_;return r;}
} // namespace irrcry::streaming
