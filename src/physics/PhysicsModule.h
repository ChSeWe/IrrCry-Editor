#pragma once

#include "physics/PhysicsTypes.h"

#include <deque>
#include <functional>
#include <mutex>
#include <vector>

namespace irrcry::physics {

/**
 * @brief Qt-free & Irrlicht-free Fixed-Timestep accumulator (1/60s, clamped 0.1s, max 4 substeps)
 *        with thread-safe Contact/Trigger event queue, interpolation alpha, and P50/P95/P99 metrics.
 */
class PhysicsModule final {
public:
    using KinematicSyncCallback = std::function<void(float fixedDt)>;

    void attachWorlds(IPhysics3DWorld* world3D, IPhysics2DWorld* world2D) noexcept;
    void resetAccumulator() noexcept;
    void clearAll();

    // Advances simulation in fixed 1/60s steps. Returns number of substeps executed.
    int step(float deltaSec, const KinematicSyncCallback& pushKinematics = nullptr);

    [[nodiscard]] float interpolationAlpha() const noexcept { return m_alpha; }
    [[nodiscard]] float accumulatorSec() const noexcept { return m_accumulatorSec; }

    // Thread-safe event queue operations
    void enqueueEvents(const std::vector<ContactEvent>& events);
    std::vector<ContactEvent> drainEvents();

    // Benchmark metrics (P50 / P95 / P99 step timing in ms)
    [[nodiscard]] PhysicsStepMetrics collectMetrics() const;
    void recordManualStepTimeMs(float ms);

private:
    IPhysics3DWorld* m_world3D{nullptr};
    IPhysics2DWorld* m_world2D{nullptr};

    float m_accumulatorSec{0.0f};
    float m_alpha{0.0f};

    mutable std::mutex m_eventMutex;
    std::vector<ContactEvent> m_eventQueue;

    mutable std::mutex m_metricsMutex;
    std::deque<float> m_stepTimesMs;
    float m_lastStepMs{0.0f};
};

} // namespace irrcry::physics
