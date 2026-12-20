#pragma once
#include "streaming/WorldStreaming.h"
#include <cstdint>
#include <unordered_set>
#include <vector>
namespace irrcry::streaming {
struct PhysicsCellChange { CellCoord cell{}; bool activate{}; };
/** Activates only a player's local static-collision neighbourhood. Backend code applies changes to Jolt. */
class PhysicsChunkStreamer final {
public:
    explicit PhysicsChunkStreamer(float cellSize = 128.0f, int neighbourRadius = 1);
    std::vector<PhysicsCellChange> update(CellCoord playerCell);
    [[nodiscard]] CellCoord worldToCell(Vec3 worldPosition) const noexcept;
    std::vector<PhysicsCellChange> updateWorldPosition(Vec3 playerPosition);
    std::vector<PhysicsCellChange> clear();
    [[nodiscard]] float cellSize() const noexcept { return cellSize_; }
    [[nodiscard]] bool isActive(CellCoord cell) const noexcept;
    [[nodiscard]] std::size_t activeCount() const noexcept { return active_.size(); }
private:
    float cellSize_;
    int radius_;
    std::unordered_set<CellCoord,CellCoordHash> active_;
};
struct FixedStepResult { std::uint32_t steps{}; double droppedSeconds{}; double accumulatorSeconds{}; };
/** Fixed 1/60s stepping with a hard maximum-substep clamp to avoid spiral-of-death. */
class FixedStepClock final {
public:
    explicit FixedStepClock(double stepSeconds = 1.0/60.0, std::uint32_t maxSubsteps = 3, double maxFrameDelta = 0.25);
    FixedStepResult advance(double frameDeltaSeconds);
    [[nodiscard]] double stepSeconds() const noexcept { return step_; }
    void reset() noexcept { accumulator_ = 0.0; }
private: double step_; std::uint32_t maxSubsteps_; double maxFrameDelta_; double accumulator_{};
};
} // namespace irrcry::streaming
