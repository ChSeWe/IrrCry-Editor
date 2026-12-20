#pragma once

#include "core/ComponentSystem.h"
#include "core/SceneBridge.h"
#include "core/Types.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace irrcry::engine {

class TerrainService;

/**
 * @brief Lightweight CryPhysics + vCloth + TriggerVolume simulator operating
 *        strictly via logical EntityId, ComponentRegistry, and core::ISceneBridge.
 */
class PhysicsService final {
public:
    using TriggerEventCallback = std::function<void(
        const std::string& eventName,
        core::EntityId sourceEntity,
        const std::string& payload
    )>;

    void reset();
    void setTriggerCallback(TriggerEventCallback cb) { m_triggerCallback = std::move(cb); }

    bool applyImpulse(
        core::EntityId entityId,
        const core::Vec3& impulse,
        core::ComponentRegistry& components
    );

    void stepSimulation(
        float deltaSec,
        core::ISceneBridge& sceneBridge,
        core::ComponentRegistry& components,
        const TerrainService* terrain,
        const core::Vec3& windVector,
        bool stepLegacyRigidBodies = true
    );

private:
    float m_elapsedSec{0.0f};
    TriggerEventCallback m_triggerCallback;
    std::unordered_map<core::EntityId, std::unordered_set<core::EntityId>> m_activeTriggerOverlaps;
};

} // namespace irrcry::engine
