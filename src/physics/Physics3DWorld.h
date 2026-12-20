#pragma once

#include "physics/PhysicsTypes.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace irrcry::physics {

/**
 * @brief Qt-free & Irrlicht-free 3D Physics World backed by Jolt Physics (IRRCRY_HAS_JOLT=1)
 *        with a compatible built-in C++20 rigid-body, contact-event & raycast solver fallback.
 */
class Physics3DWorld final : public IPhysics3DWorld {
public:
    Physics3DWorld();
    ~Physics3DWorld() override;

    Physics3DWorld(const Physics3DWorld&) = delete;
    Physics3DWorld& operator=(const Physics3DWorld&) = delete;

    void clear() override;
    void setGravity(const core::Vec3& gravity) override;
    [[nodiscard]] core::Vec3 gravity() const noexcept override { return m_gravity; }

    BodyHandle createOrUpdateBody(const Body3DDesc& desc) override;
    bool removeBody(core::EntityId entityId) override;
    [[nodiscard]] bool hasBody(core::EntityId entityId) const override;

    bool setKinematicTarget(core::EntityId entityId, const core::Vec3& pos, const core::Vec3& eulerDeg) override;
    bool addForce(core::EntityId entityId, const core::Vec3& force) override;
    bool addImpulse(core::EntityId entityId, const core::Vec3& impulse) override;
    bool setLinearVelocity(core::EntityId entityId, const core::Vec3& velocity) override;

    [[nodiscard]] std::optional<core::Vec3> getLinearVelocity(core::EntityId entityId) const override;
    [[nodiscard]] bool isGrounded(core::EntityId entityId) const override;
    [[nodiscard]] std::optional<Body3DState> getBodyState(core::EntityId entityId) const override;
    [[nodiscard]] std::vector<Body3DState> allBodyStates() const override;

    void step(float fixedDt, std::vector<ContactEvent>& outEvents) override;
    [[nodiscard]] RaycastHit3D raycast(const core::Vec3& origin, const core::Vec3& dir, float maxDistance) const override;
    [[nodiscard]] std::vector<DebugLine3D> collectDebugLines() const override;

    void recordDebugRay(const core::Vec3& start, const core::Vec3& end);
    void clearDebugRays();

    [[nodiscard]] std::size_t activeBodyCount() const override;
    [[nodiscard]] std::size_t sleepingBodyCount() const override;
    [[nodiscard]] std::size_t lastBroadphasePairs() const override { return m_lastBroadphasePairs; }
    [[nodiscard]] std::size_t lastContactCount() const override { return m_lastContactCount; }
    [[nodiscard]] std::string backendName() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;

    core::Vec3 m_gravity{0.0f, -9.81f, 0.0f};
    std::size_t m_lastBroadphasePairs{0};
    std::size_t m_lastContactCount{0};
    mutable std::vector<DebugLine3D> m_debugRays;
};

} // namespace irrcry::physics
