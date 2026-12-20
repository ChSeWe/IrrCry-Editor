#include "physics/PhysicsModule.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <chrono>

namespace irrcry::physics {

namespace {
constexpr std::size_t kMaxTimingSamples = 256;

float computePercentile(std::vector<float> sorted, float pct) {
    if (sorted.empty()) return 0.0f;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t idx = static_cast<std::size_t>(
        std::clamp(pct * static_cast<float>(sorted.size() - 1), 0.0f, static_cast<float>(sorted.size() - 1))
    );
    return sorted[idx];
}
} // namespace

void PhysicsModule::attachWorlds(IPhysics3DWorld* world3D, IPhysics2DWorld* world2D) noexcept {
    m_world3D = world3D;
    m_world2D = world2D;
}

void PhysicsModule::resetAccumulator() noexcept {
    m_accumulatorSec = 0.0f;
    m_alpha = 0.0f;
    std::lock_guard<std::mutex> lock(m_eventMutex);
    m_eventQueue.clear();
}

void PhysicsModule::clearAll() {
    if (m_world3D != nullptr) m_world3D->clear();
    if (m_world2D != nullptr) m_world2D->clear();
    resetAccumulator();
    std::lock_guard<std::mutex> mlock(m_metricsMutex);
    m_stepTimesMs.clear();
    m_lastStepMs = 0.0f;
}

int PhysicsModule::step(float deltaSec, const KinematicSyncCallback& pushKinematics) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Physics.FixedStep");
    const float frameDt = std::clamp(deltaSec, 0.0f, kMaxFrameDt);
    m_accumulatorSec += frameDt;

    int substeps = 0;
    std::vector<ContactEvent> stepEvents;

    while (m_accumulatorSec >= kFixedDt && substeps < kMaxSubsteps) {
        const auto t0 = std::chrono::steady_clock::now();

        if (pushKinematics) {
            pushKinematics(kFixedDt);
        }

        if (m_world3D != nullptr) {
            m_world3D->step(kFixedDt, stepEvents);
        }
        if (m_world2D != nullptr) {
            m_world2D->step(kFixedDt, stepEvents);
        }

        const auto t1 = std::chrono::steady_clock::now();
        const float ms = std::chrono::duration<float, std::milli>(t1 - t0).count();
        recordManualStepTimeMs(ms);

        m_accumulatorSec -= kFixedDt;
        ++substeps;
    }

    // Drop excess accumulator if frame stutter hit max substeps
    if (substeps == kMaxSubsteps && m_accumulatorSec > kFixedDt) {
        m_accumulatorSec = kFixedDt * 0.5f;
    }

    m_alpha = std::clamp(m_accumulatorSec / kFixedDt, 0.0f, 1.0f);

    if (!stepEvents.empty()) {
        enqueueEvents(stepEvents);
    }

    return substeps;
}

void PhysicsModule::enqueueEvents(const std::vector<ContactEvent>& events) {
    std::lock_guard<std::mutex> lock(m_eventMutex);
    m_eventQueue.insert(m_eventQueue.end(), events.begin(), events.end());
}

std::vector<ContactEvent> PhysicsModule::drainEvents() {
    std::lock_guard<std::mutex> lock(m_eventMutex);
    std::vector<ContactEvent> out = std::move(m_eventQueue);
    m_eventQueue.clear();
    return out;
}

void PhysicsModule::recordManualStepTimeMs(float ms) {
    std::lock_guard<std::mutex> lock(m_metricsMutex);
    m_lastStepMs = ms;
    m_stepTimesMs.push_back(ms);
    if (m_stepTimesMs.size() > kMaxTimingSamples) {
        m_stepTimesMs.pop_front();
    }
}

PhysicsStepMetrics PhysicsModule::collectMetrics() const {
    PhysicsStepMetrics m;
    {
        std::lock_guard<std::mutex> lock(m_metricsMutex);
        m.lastStepMs = m_lastStepMs;
        std::vector<float> samples(m_stepTimesMs.begin(), m_stepTimesMs.end());
        m.p50StepMs = computePercentile(samples, 0.50f);
        m.p95StepMs = computePercentile(samples, 0.95f);
        m.p99StepMs = computePercentile(samples, 0.99f);
    }
    if (m_world3D != nullptr) {
        m.activeBodies3D = m_world3D->activeBodyCount();
        m.sleepingBodies3D = m_world3D->sleepingBodyCount();
        m.broadphasePairs += m_world3D->lastBroadphasePairs();
        m.contactPoints += m_world3D->lastContactCount();
        m.backend3D = m_world3D->backendName();
    }
    if (m_world2D != nullptr) {
        m.activeBodies2D = m_world2D->activeBodyCount();
        m.broadphasePairs += m_world2D->lastBroadphasePairs();
        m.contactPoints += m_world2D->lastContactCount();
        m.backend2D = m_world2D->backendName();
    }
    return m;
}

} // namespace irrcry::physics
