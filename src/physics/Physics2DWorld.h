#pragma once

#include "physics/PhysicsTypes.h"

#include <memory>
#include <optional>
#include <vector>

namespace irrcry::physics {

/**
 * @brief Qt-free & Irrlicht-free 2D Physics World backed by Box2D v3 (IRRCRY_HAS_BOX2D=1)
 *        with meter-scale simulation (pixelToMeters = 1/32), CCD, One-Way contacts,
 *        Sensor/Trigger events, Raycasts, and Wireframe Debug-Draw.
 */
class Physics2DWorld final : public IPhysics2DWorld {
public:
    Physics2DWorld();
    ~Physics2DWorld() override;

    Physics2DWorld(const Physics2DWorld&) = delete;
    Physics2DWorld& operator=(const Physics2DWorld&) = delete;

    void clear() override;
    void setGravityPx(const core::Vec2& gravityPxPerSecSq) override;
    [[nodiscard]] core::Vec2 gravityPx() const noexcept override { return m_gravityPx; }

    BodyHandle createOrUpdateBody(const Body2DDesc& desc) override;
    bool removeBody(core::Node2DId nodeId) override;
    [[nodiscard]] bool hasBody(core::Node2DId nodeId) const override;

    bool setKinematicTarget(core::Node2DId nodeId, const core::Vec2& posPx, float rotDeg) override;
    bool applyLinearImpulse(core::Node2DId nodeId, const core::Vec2& impulsePx) override;
    bool setVelocity(core::Node2DId nodeId, const core::Vec2& velPxPerSec) override;

    [[nodiscard]] std::optional<core::Vec2> getVelocity(core::Node2DId nodeId) const override;
    [[nodiscard]] bool isGrounded(core::Node2DId nodeId) const override;
    [[nodiscard]] std::optional<Body2DState> getBodyState(core::Node2DId nodeId) const override;
    [[nodiscard]] std::vector<Body2DState> allBodyStates() const override;

    void step(float fixedDt, std::vector<ContactEvent>& outEvents) override;
    [[nodiscard]] RaycastHit2D raycastPx(const core::Vec2& originPx, const core::Vec2& dir, float maxDistancePx) const override;
    [[nodiscard]] std::vector<DebugLine2D> collectDebugLines() const override;

    [[nodiscard]] std::size_t activeBodyCount() const override;
    [[nodiscard]] std::size_t lastBroadphasePairs() const override { return m_lastBroadphasePairs; }
    [[nodiscard]] std::size_t lastContactCount() const override { return m_lastContactCount; }
    [[nodiscard]] std::string backendName() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;

    core::Vec2 m_gravityPx{0.0f, 980.0f}; // +Y downward in native 2D pixel space
    std::size_t m_lastBroadphasePairs{0};
    std::size_t m_lastContactCount{0};
    mutable std::vector<DebugLine2D> m_debugRays;
};

} // namespace irrcry::physics
