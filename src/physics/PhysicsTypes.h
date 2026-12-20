#pragma once

#include "core/Types.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace irrcry::physics {

struct BodyHandleTag {};
using BodyHandle = core::StrongId<BodyHandleTag>;

constexpr float kFixedDt        = 1.0f / 60.0f; // 16.67 ms fixed step
constexpr float kMaxFrameDt     = 0.1f;         // Clamp to avoid spiral of death
constexpr int   kMaxSubsteps    = 4;
constexpr float kPixelsPerMeter = 32.0f;
constexpr float kMetersPerPixel = 1.0f / kPixelsPerMeter;

enum class MotionType : std::uint8_t {
    Static = 0,
    Kinematic,
    Dynamic
};

enum class ShapeType : std::uint8_t {
    Box = 0,
    Sphere,
    Capsule,
    Circle2D,
    Polygon2D
};

[[nodiscard]] inline std::string toString(MotionType m) {
    switch (m) {
        case MotionType::Static:    return "Static";
        case MotionType::Kinematic: return "Kinematic";
        case MotionType::Dynamic:   return "Dynamic";
    }
    return "Dynamic";
}

[[nodiscard]] inline std::string toString(ShapeType s) {
    switch (s) {
        case ShapeType::Box:       return "Box";
        case ShapeType::Sphere:    return "Sphere";
        case ShapeType::Capsule:   return "Capsule";
        case ShapeType::Circle2D:  return "Circle2D";
        case ShapeType::Polygon2D: return "Polygon2D";
    }
    return "Box";
}

struct Quat {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    float w{1.0f};
};

[[nodiscard]] inline Quat eulerDegToQuat(const core::Vec3& eulerDeg) noexcept {
    constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;
    const float rx = eulerDeg.x * kDeg2Rad * 0.5f;
    const float ry = eulerDeg.y * kDeg2Rad * 0.5f;
    const float rz = eulerDeg.z * kDeg2Rad * 0.5f;

    const float cx = std::cos(rx), sx = std::sin(rx);
    const float cy = std::cos(ry), sy = std::sin(ry);
    const float cz = std::cos(rz), sz = std::sin(rz);

    return {
        sx * cy * cz - cx * sy * sz,
        cx * sy * cz + sx * cy * sz,
        cx * cy * sz - sx * sy * cz,
        cx * cy * cz + sx * sy * sz
    };
}

[[nodiscard]] inline core::Vec3 quatToEulerDeg(const Quat& q) noexcept {
    constexpr float kRad2Deg = 180.0f / 3.14159265358979323846f;
    const float sinr_cosp = 2.0f * (q.w * q.x + q.y * q.z);
    const float cosr_cosp = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
    const float roll = std::atan2(sinr_cosp, cosr_cosp);

    const float sinp = 2.0f * (q.w * q.y - q.z * q.x);
    const float pitch = (std::abs(sinp) >= 1.0f)
        ? std::copysign(3.14159265358979323846f * 0.5f, sinp)
        : std::asin(sinp);

    const float siny_cosp = 2.0f * (q.w * q.z + q.x * q.y);
    const float cosy_cosp = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    const float yaw = std::atan2(siny_cosp, cosy_cosp);

    return {roll * kRad2Deg, pitch * kRad2Deg, yaw * kRad2Deg};
}

struct ShapeDesc {
    ShapeType type{ShapeType::Box};
    core::Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    float radius{0.5f};
    float halfHeight{0.5f};
    core::Vec2 halfExtents2D{16.0f, 16.0f}; // Pixel space for 2D registration
    std::vector<core::Vec2> polygonVerticesPx;
    bool isTrigger{false};
    bool oneWay2D{false};
};

struct Body3DDesc {
    core::EntityId entityId;
    MotionType motionType{MotionType::Dynamic};
    ShapeDesc shape;
    core::Vec3 position{0.0f, 0.0f, 0.0f};
    core::Vec3 rotationEulerDeg{0.0f, 0.0f, 0.0f};
    float mass{10.0f};
    float friction{0.5f};
    float restitution{0.25f};
    float linearDamping{0.05f};
    float gravityScale{1.0f};
    bool ccdEnabled{false};
    core::Vec3 velocity{0.0f, 0.0f, 0.0f};
};

struct Body2DDesc {
    core::Node2DId nodeId;
    MotionType motionType{MotionType::Dynamic};
    ShapeDesc shape;
    core::Vec2 positionPx{0.0f, 0.0f};
    float rotationDeg{0.0f};
    float mass{1.0f};
    float friction{0.4f};
    float restitution{0.15f};
    float linearDamping{0.02f};
    float gravityScale{1.0f};
    bool ccdEnabled{true};
    bool fixedRotation{true};
    core::Vec2 velocityPx{0.0f, 0.0f};
};

struct Body3DState {
    core::EntityId entityId;
    MotionType motionType{MotionType::Static};
    ShapeDesc shape;
    core::Vec3 position;
    core::Vec3 prevPosition;
    Quat rotation;
    Quat prevRotation;
    core::Vec3 linearVelocity;
    bool sleeping{false};
    bool grounded{false};
};

struct Body2DState {
    core::Node2DId nodeId;
    MotionType motionType{MotionType::Static};
    ShapeDesc shape;
    core::Vec2 positionPx;
    core::Vec2 prevPositionPx;
    float rotationDeg{0.0f};
    float prevRotationDeg{0.0f};
    core::Vec2 linearVelocityPx;
    bool sleeping{false};
    bool grounded{false};
};

enum class ContactEventType : std::uint8_t {
    CollisionEnter = 0,
    CollisionExit,
    TriggerEnter,
    TriggerExit
};

struct ContactEvent {
    ContactEventType type{ContactEventType::CollisionEnter};
    bool is2D{false};
    core::EntityId entityA;
    core::EntityId entityB;
    core::Node2DId node2DA;
    core::Node2DId node2DB;
    core::Vec3 hitPoint;
    core::Vec3 normal{0.0f, 1.0f, 0.0f};
};

struct RaycastHit3D {
    bool hit{false};
    core::EntityId entityId;
    float distance{0.0f};
    core::Vec3 point;
    core::Vec3 normal{0.0f, 1.0f, 0.0f};
};

struct RaycastHit2D {
    bool hit{false};
    core::Node2DId nodeId;
    float distancePx{0.0f};
    core::Vec2 pointPx;
    core::Vec2 normal{0.0f, -1.0f};
};

enum class DebugLineColor : std::uint8_t {
    StaticGreen = 0,   // Static collider
    SleepingBlue,      // Sleeping dynamic body
    ActiveOrange,      // Active dynamic body
    TriggerRed         // Trigger volume or Raycast line
};

struct DebugLine3D {
    core::Vec3 start;
    core::Vec3 end;
    DebugLineColor color{DebugLineColor::ActiveOrange};
};

struct DebugLine2D {
    core::Vec2 startPx;
    core::Vec2 endPx;
    DebugLineColor color{DebugLineColor::ActiveOrange};
};

struct PhysicsStepMetrics {
    float lastStepMs{0.0f};
    float p50StepMs{0.0f};
    float p95StepMs{0.0f};
    float p99StepMs{0.0f};
    std::size_t activeBodies3D{0};
    std::size_t sleepingBodies3D{0};
    std::size_t activeBodies2D{0};
    std::size_t broadphasePairs{0};
    std::size_t contactPoints{0};
    std::string backend3D{"BuiltIn-3D"};
    std::string backend2D{"BuiltIn-2D"};
};

class IPhysics3DWorld {
public:
    virtual ~IPhysics3DWorld() = default;

    virtual void clear() = 0;
    virtual void setGravity(const core::Vec3& gravity) = 0;
    [[nodiscard]] virtual core::Vec3 gravity() const noexcept = 0;

    virtual BodyHandle createOrUpdateBody(const Body3DDesc& desc) = 0;
    virtual bool removeBody(core::EntityId entityId) = 0;
    [[nodiscard]] virtual bool hasBody(core::EntityId entityId) const = 0;

    virtual bool setKinematicTarget(core::EntityId entityId, const core::Vec3& pos, const core::Vec3& eulerDeg) = 0;
    virtual bool addForce(core::EntityId entityId, const core::Vec3& force) = 0;
    virtual bool addImpulse(core::EntityId entityId, const core::Vec3& impulse) = 0;
    virtual bool setLinearVelocity(core::EntityId entityId, const core::Vec3& velocity) = 0;

    [[nodiscard]] virtual std::optional<core::Vec3> getLinearVelocity(core::EntityId entityId) const = 0;
    [[nodiscard]] virtual bool isGrounded(core::EntityId entityId) const = 0;
    [[nodiscard]] virtual std::optional<Body3DState> getBodyState(core::EntityId entityId) const = 0;
    [[nodiscard]] virtual std::vector<Body3DState> allBodyStates() const = 0;

    virtual void step(float fixedDt, std::vector<ContactEvent>& outEvents) = 0;
    [[nodiscard]] virtual RaycastHit3D raycast(const core::Vec3& origin, const core::Vec3& dir, float maxDistance) const = 0;
    [[nodiscard]] virtual std::vector<DebugLine3D> collectDebugLines() const = 0;

    [[nodiscard]] virtual std::size_t activeBodyCount() const = 0;
    [[nodiscard]] virtual std::size_t sleepingBodyCount() const = 0;
    [[nodiscard]] virtual std::size_t lastBroadphasePairs() const = 0;
    [[nodiscard]] virtual std::size_t lastContactCount() const = 0;
    [[nodiscard]] virtual std::string backendName() const = 0;
};

class IPhysics2DWorld {
public:
    virtual ~IPhysics2DWorld() = default;

    virtual void clear() = 0;
    virtual void setGravityPx(const core::Vec2& gravityPxPerSecSq) = 0;
    [[nodiscard]] virtual core::Vec2 gravityPx() const noexcept = 0;

    virtual BodyHandle createOrUpdateBody(const Body2DDesc& desc) = 0;
    virtual bool removeBody(core::Node2DId nodeId) = 0;
    [[nodiscard]] virtual bool hasBody(core::Node2DId nodeId) const = 0;

    virtual bool setKinematicTarget(core::Node2DId nodeId, const core::Vec2& posPx, float rotDeg) = 0;
    virtual bool applyLinearImpulse(core::Node2DId nodeId, const core::Vec2& impulsePx) = 0;
    virtual bool setVelocity(core::Node2DId nodeId, const core::Vec2& velPxPerSec) = 0;

    [[nodiscard]] virtual std::optional<core::Vec2> getVelocity(core::Node2DId nodeId) const = 0;
    [[nodiscard]] virtual bool isGrounded(core::Node2DId nodeId) const = 0;
    [[nodiscard]] virtual std::optional<Body2DState> getBodyState(core::Node2DId nodeId) const = 0;
    [[nodiscard]] virtual std::vector<Body2DState> allBodyStates() const = 0;

    virtual void step(float fixedDt, std::vector<ContactEvent>& outEvents) = 0;
    [[nodiscard]] virtual RaycastHit2D raycastPx(const core::Vec2& originPx, const core::Vec2& dir, float maxDistancePx) const = 0;
    [[nodiscard]] virtual std::vector<DebugLine2D> collectDebugLines() const = 0;

    [[nodiscard]] virtual std::size_t activeBodyCount() const = 0;
    [[nodiscard]] virtual std::size_t lastBroadphasePairs() const = 0;
    [[nodiscard]] virtual std::size_t lastContactCount() const = 0;
    [[nodiscard]] virtual std::string backendName() const = 0;
};

} // namespace irrcry::physics
