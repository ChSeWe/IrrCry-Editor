#pragma once

#include "core/ComponentSystem.h"
#include "core/SceneBridge.h"
#include "core/Types.h"
#include "physics/Physics2DWorld.h"
#include "physics/Physics3DWorld.h"
#include "physics/PhysicsModule.h"

#include <functional>
#include <unordered_map>

namespace irr::video {
class IVideoDriver;
}

namespace irrcry::engine {

class Scene2DService;
class TerrainService;

/**
 * @brief Qt-free engine bridge syncing logical EntityId / Node2DId <-> Physics3DWorld (Jolt)
 *        & Physics2DWorld (Box2D), storing Play/Stop restore transforms, forwarding
 *        ContactEvents, and rendering Wireframe Debug-Draw via IVideoDriver::draw3DLine().
 */
class IrrlichtPhysicsBridge final {
public:
    using PhysicsEventCallback = std::function<void(const physics::ContactEvent&)>;

    IrrlichtPhysicsBridge();

    void setEventCallback(PhysicsEventCallback cb) { m_eventCallback = std::move(cb); }

    void rebuildAndCaptureInitialState(
        const core::ISceneBridge& sceneBridge,
        const core::ComponentRegistry& components,
        const Scene2DService& scene2D,
        const TerrainService* terrain
    );

    void step(
        float deltaSec,
        core::ISceneBridge& sceneBridge,
        core::ComponentRegistry& components,
        Scene2DService& scene2D,
        const TerrainService* terrain
    );

    void stopAndRestoreInitialState(
        core::ISceneBridge& sceneBridge,
        core::ComponentRegistry& components,
        Scene2DService& scene2D
    );

    void renderDebugOverlay3D(irr::video::IVideoDriver* driver) const;

    [[nodiscard]] physics::PhysicsModule& module() noexcept { return m_module; }
    [[nodiscard]] const physics::PhysicsModule& module() const noexcept { return m_module; }
    [[nodiscard]] physics::Physics3DWorld& world3D() noexcept { return m_world3D; }
    [[nodiscard]] const physics::Physics3DWorld& world3D() const noexcept { return m_world3D; }
    [[nodiscard]] physics::Physics2DWorld& world2D() noexcept { return m_world2D; }
    [[nodiscard]] const physics::Physics2DWorld& world2D() const noexcept { return m_world2D; }
    [[nodiscard]] bool hasCapturedPlayState() const noexcept { return m_activeSession; }

private:
    physics::Physics3DWorld m_world3D;
    physics::Physics2DWorld m_world2D;
    physics::PhysicsModule  m_module;
    PhysicsEventCallback    m_eventCallback;

    bool m_activeSession{false};
    std::unordered_map<core::EntityId, core::Transform>   m_initialTransforms3D;
    std::unordered_map<core::Node2DId, core::Transform2D> m_initialTransforms2D;
};

} // namespace irrcry::engine
