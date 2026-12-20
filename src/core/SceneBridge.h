#pragma once

#include "core/Types.h"

#include <optional>
#include <string>

namespace irrcry::core {

/**
 * @brief Qt-free and Irrlicht-free runtime interface used by GraphCore and
 *        Gameplay subsystems to read/write scene, environment, audio, physics,
 *        and UI state strictly via logical EntityId.
 */
class ISceneBridge {
public:
    virtual ~ISceneBridge() = default;

    // --- Transform & Visibility ---
    [[nodiscard]] virtual std::optional<Vec3> getEntityPosition(EntityId id) const = 0;
    virtual bool setEntityPosition(EntityId id, const Vec3& pos) = 0;

    [[nodiscard]] virtual std::optional<Vec3> getEntityRotation(EntityId id) const = 0;
    virtual bool setEntityRotation(EntityId id, const Vec3& rotDeg) = 0;
    // Parent-relative transform support. Bridges that do not expose hierarchies
    // behave as root nodes with unit scale.
    [[nodiscard]] virtual std::optional<EntityId> getEntityParent(EntityId id) const { (void)id; return std::nullopt; }
    [[nodiscard]] virtual std::optional<Vec3> getEntityScale(EntityId id) const { (void)id; return Vec3{1.0f, 1.0f, 1.0f}; }
    virtual bool setEntityScale(EntityId id, const Vec3& scale) { (void)id; (void)scale; return false; }

    [[nodiscard]] virtual std::optional<bool> isEntityVisible(EntityId id) const = 0;
    virtual bool setEntityVisible(EntityId id, bool visible) = 0;

    // --- Gameplay Hooks (Physics, Audio, Environment, UI) ---
    virtual bool applyPhysicsImpulse(EntityId id, const Vec3& impulse) {
        (void)id; (void)impulse;
        return false;
    }
    virtual bool playAudioTrigger(const std::string& triggerName, EntityId sourceEntity = {}) {
        (void)triggerName; (void)sourceEntity;
        return false;
    }
    virtual bool stopAudioTrigger(const std::string& triggerName) {
        (void)triggerName;
        return false;
    }
    virtual void setEnvironmentTimeOfDay(float hours0To24) {
        (void)hours0To24;
    }
    virtual void showHudMessage(const std::string& text, float durationSec = 3.0f) {
        (void)text; (void)durationSec;
    }
    virtual bool setAITarget(EntityId id, const Vec3& target) {
        (void)id; (void)target;
        return false;
    }

    // --- 2D Native Pixel Engine Hooks (Godot 2D + Unity 2D) ---
    [[nodiscard]] virtual std::optional<Vec2> getNode2DPosition(Node2DId id) const {
        (void)id;
        return std::nullopt;
    }
    virtual bool setNode2DPosition(Node2DId id, const Vec2& posPx) {
        (void)id; (void)posPx;
        return false;
    }
    virtual bool setNode2DVisible(Node2DId id, bool visible) {
        (void)id; (void)visible;
        return false;
    }
    virtual bool moveAndSlide2D(Node2DId id, const Vec2& velocityPxPerSec, float deltaSec) {
        (void)id; (void)velocityPxPerSec; (void)deltaSec;
        return false;
    }
    virtual bool playSpriteAnim2D(Node2DId id, const std::string& clipName) {
        (void)id; (void)clipName;
        return false;
    }
    virtual bool setTile2D(Node2DId tileMapId, int cellX, int cellY, int tileId) {
        (void)tileMapId; (void)cellX; (void)cellY; (void)tileId;
        return false;
    }
    virtual bool playAudioRandomizer(const std::string& triggerCsv, float pitchMin, float pitchMax) {
        (void)triggerCsv; (void)pitchMin; (void)pitchMax;
        return false;
    }

    // --- Unity Animator / Cinemachine / Shader Hooks ---
    virtual bool setAnimatorFloat(const std::string& controllerName, const std::string& param, float value) {
        (void)controllerName; (void)param; (void)value;
        return false;
    }
    virtual bool triggerAnimatorEvent(const std::string& controllerName, const std::string& triggerName) {
        (void)controllerName; (void)triggerName;
        return false;
    }
    virtual bool switchVirtualCamera2D(Node2DId camId, float blendSec) {
        (void)camId; (void)blendSec;
        return false;
    }
    virtual bool setShader2DUniform(Node2DId id, const std::string& uniformName, float value) {
        (void)id; (void)uniformName; (void)value;
        return false;
    }

    // --- Jolt 3D & Box2D 2D Physics Actions & Queries ---
    struct RaycastResult3D {
        bool hit{false};
        EntityId entityId;
        float distance{0.0f};
        Vec3 point;
        Vec3 normal{0.0f, 1.0f, 0.0f};
    };

    virtual bool addPhysicsForce3D(EntityId id, const Vec3& force) {
        (void)id; (void)force;
        return false;
    }
    virtual bool setPhysicsLinearVelocity3D(EntityId id, const Vec3& velocity) {
        (void)id; (void)velocity;
        return false;
    }
    [[nodiscard]] virtual RaycastResult3D raycastPhysics3D(const Vec3& origin, const Vec3& dir, float maxDistance) {
        (void)origin; (void)dir; (void)maxDistance;
        return {};
    }
    virtual bool applyPhysicsImpulse2D(Node2DId id, const Vec2& impulsePx) {
        (void)id; (void)impulsePx;
        return false;
    }
    virtual bool setPhysicsVelocity2D(Node2DId id, const Vec2& velocityPxPerSec) {
        (void)id; (void)velocityPxPerSec;
        return false;
    }
    [[nodiscard]] virtual std::optional<Vec3> getPhysicsVelocity3D(EntityId id) const {
        (void)id;
        return std::nullopt;
    }
    [[nodiscard]] virtual std::optional<Vec2> getPhysicsVelocity2D(Node2DId id) const {
        (void)id;
        return std::nullopt;
    }
    [[nodiscard]] virtual bool isPhysicsGrounded3D(EntityId id) const {
        (void)id;
        return false;
    }
    [[nodiscard]] virtual bool isPhysicsGrounded2D(Node2DId id) const {
        (void)id;
        return false;
    }
};

} // namespace irrcry::core
