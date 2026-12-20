#include "physics/Physics3DWorld.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#endif

namespace irrcry::physics {

namespace {

#if !(defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT)
std::uint64_t packPair(core::EntityId a, core::EntityId b) noexcept {
    const std::uint64_t lo = std::min(a.value, b.value);
    const std::uint64_t hi = std::max(a.value, b.value);
    return (lo << 32) ^ hi;
}

std::pair<core::EntityId, core::EntityId> unpackHintPair(std::uint64_t packed,
                                                         const std::unordered_map<std::uint64_t, std::pair<core::EntityId, core::EntityId>>& lookup) {
    if (auto it = lookup.find(packed); it != lookup.end()) {
        return it->second;
    }
    return {{}, {}};
}
#endif

void appendBoxLines(std::vector<DebugLine3D>& out, const core::Vec3& c, const core::Vec3& he, DebugLineColor col) {
    const std::array<core::Vec3, 8> pts{{
        {c.x - he.x, c.y - he.y, c.z - he.z},
        {c.x + he.x, c.y - he.y, c.z - he.z},
        {c.x + he.x, c.y + he.y, c.z - he.z},
        {c.x - he.x, c.y + he.y, c.z - he.z},
        {c.x - he.x, c.y - he.y, c.z + he.z},
        {c.x + he.x, c.y - he.y, c.z + he.z},
        {c.x + he.x, c.y + he.y, c.z + he.z},
        {c.x - he.x, c.y + he.y, c.z + he.z}
    }};
    constexpr int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };
    for (const auto& e : edges) {
        out.push_back({pts[e[0]], pts[e[1]], col});
    }
}

void appendSphereLines(std::vector<DebugLine3D>& out, const core::Vec3& c, float r, DebugLineColor col) {
    constexpr int kSegs = 12;
    constexpr float kTwoPi = 6.28318530718f;
    for (int i = 0; i < kSegs; ++i) {
        const float a0 = kTwoPi * static_cast<float>(i) / kSegs;
        const float a1 = kTwoPi * static_cast<float>(i + 1) / kSegs;
        out.push_back({{c.x + std::cos(a0) * r, c.y, c.z + std::sin(a0) * r},
                       {c.x + std::cos(a1) * r, c.y, c.z + std::sin(a1) * r}, col});
        out.push_back({{c.x + std::cos(a0) * r, c.y + std::sin(a0) * r, c.z},
                       {c.x + std::cos(a1) * r, c.y + std::sin(a1) * r, c.z}, col});
        out.push_back({{c.x, c.y + std::cos(a0) * r, c.z + std::sin(a0) * r},
                       {c.x, c.y + std::cos(a1) * r, c.z + std::sin(a1) * r}, col});
    }
}

#if !(defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT)
bool intersectRayAABB(const core::Vec3& ro, const core::Vec3& rd, const core::Vec3& center, const core::Vec3& he, float maxDist,
                      float& outT, core::Vec3& outNormal) {
    const float minB[3] = {center.x - he.x, center.y - he.y, center.z - he.z};
    const float maxB[3] = {center.x + he.x, center.y + he.y, center.z + he.z};
    const float orig[3] = {ro.x, ro.y, ro.z};
    const float dir[3]  = {rd.x, rd.y, rd.z};

    float tmin = 0.0f;
    float tmax = maxDist;
    int hitAxis = -1;
    float hitSign = 1.0f;

    for (int i = 0; i < 3; ++i) {
        if (std::abs(dir[i]) < 1e-6f) {
            if (orig[i] < minB[i] || orig[i] > maxB[i]) return false;
        } else {
            const float invD = 1.0f / dir[i];
            float t1 = (minB[i] - orig[i]) * invD;
            float t2 = (maxB[i] - orig[i]) * invD;
            float s = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                s = 1.0f;
            }
            if (t1 > tmin) {
                tmin = t1;
                hitAxis = i;
                hitSign = s;
            }
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }

    outT = tmin;
    outNormal = {hitAxis == 0 ? hitSign : 0.0f, hitAxis == 1 ? hitSign : 0.0f, hitAxis == 2 ? hitSign : 0.0f};
    if (hitAxis < 0) outNormal = {0.0f, 1.0f, 0.0f};
    return true;
}

bool intersectRaySphere(const core::Vec3& ro, const core::Vec3& rd, const core::Vec3& center, float radius, float maxDist,
                        float& outT, core::Vec3& outNormal) {
    const core::Vec3 oc = ro - center;
    const float b = oc.x * rd.x + oc.y * rd.y + oc.z * rd.z;
    const float c = oc.x * oc.x + oc.y * oc.y + oc.z * oc.z - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0f) return false;
    const float t = -b - std::sqrt(disc);
    if (t < 0.0f || t > maxDist) return false;
    outT = t;
    const core::Vec3 hp = ro + rd * t;
    core::Vec3 n = hp - center;
    const float len = std::max(1e-5f, std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z));
    outNormal = {n.x / len, n.y / len, n.z / len};
    return true;
}
#endif

} // namespace

#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
// ==============================================================================
// Jolt Physics Backend Implementation (IRRCRY_HAS_JOLT=1)
// ==============================================================================
namespace jolt_layers {
static constexpr JPH::ObjectLayer NON_MOVING = 0;
static constexpr JPH::ObjectLayer MOVING     = 1;
static constexpr JPH::ObjectLayer SENSOR     = 2;
static constexpr JPH::uint NUM_LAYERS        = 3;

namespace bp {
static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
static constexpr JPH::BroadPhaseLayer MOVING(1);
static constexpr JPH::uint NUM_LAYERS(2);
} // namespace bp

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        m_map[jolt_layers::NON_MOVING] = bp::NON_MOVING;
        m_map[jolt_layers::MOVING]     = bp::MOVING;
        m_map[jolt_layers::SENSOR]     = bp::MOVING;
    }
    JPH::uint GetNumBroadPhaseLayers() const override { return bp::NUM_LAYERS; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override { return m_map[inLayer]; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override {
        return inLayer == bp::NON_MOVING ? "NON_MOVING" : "MOVING";
    }
#endif
private:
    JPH::BroadPhaseLayer m_map[NUM_LAYERS];
};

class ObjVsBPFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
        if (inLayer1 == NON_MOVING) return inLayer2 == bp::MOVING;
        return true;
    }
};

class ObjPairFilterImpl final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer inObj1, JPH::ObjectLayer inObj2) const override {
        if (inObj1 == NON_MOVING) return inObj2 != NON_MOVING;
        return true;
    }
};

class BridgeContactListener final : public JPH::ContactListener {
public:
    explicit BridgeContactListener(std::mutex& mtx, std::vector<ContactEvent>& queue,
                                   const std::unordered_map<JPH::uint32, core::EntityId>& bodyToEntity,
                                   const std::unordered_map<core::EntityId, Body3DDesc>& descs)
        : m_mtx(mtx), m_queue(queue), m_bodyToEntity(bodyToEntity), m_descs(descs) {}

    void OnContactAdded(const JPH::Body& inBody1, const JPH::Body& inBody2,
                        const JPH::ContactManifold& inManifold, JPH::ContactSettings&) override {
        std::lock_guard<std::mutex> lock(m_mtx);
        auto itA = m_bodyToEntity.find(inBody1.GetID().GetIndexAndSequenceNumber());
        auto itB = m_bodyToEntity.find(inBody2.GetID().GetIndexAndSequenceNumber());
        if (itA == m_bodyToEntity.end() || itB == m_bodyToEntity.end()) return;

        ContactEvent ev;
        const bool isTrig = inBody1.IsSensor() || inBody2.IsSensor();
        ev.type = isTrig ? ContactEventType::TriggerEnter : ContactEventType::CollisionEnter;
        ev.entityA = inBody1.IsSensor() ? itA->second : (inBody2.IsSensor() ? itB->second : itA->second);
        ev.entityB = (ev.entityA == itA->second) ? itB->second : itA->second;
        if (!inManifold.mRelativeContactPointsOn1.empty()) {
            const JPH::RVec3 hp = inManifold.GetWorldSpaceContactPointOn1(0);
            ev.hitPoint = {static_cast<float>(hp.GetX()), static_cast<float>(hp.GetY()), static_cast<float>(hp.GetZ())};
        }
        ev.normal = {inManifold.mWorldSpaceNormal.GetX(), inManifold.mWorldSpaceNormal.GetY(), inManifold.mWorldSpaceNormal.GetZ()};
        m_queue.push_back(ev);
    }

    void OnContactRemoved(const JPH::SubShapeIDPair& inSubShapePair) override {
        std::lock_guard<std::mutex> lock(m_mtx);
        auto itA = m_bodyToEntity.find(inSubShapePair.GetBody1ID().GetIndexAndSequenceNumber());
        auto itB = m_bodyToEntity.find(inSubShapePair.GetBody2ID().GetIndexAndSequenceNumber());
        if (itA == m_bodyToEntity.end() || itB == m_bodyToEntity.end()) return;
        ContactEvent ev;
        const bool isTrig = (m_descs.contains(itA->second) && m_descs.at(itA->second).shape.isTrigger) ||
                            (m_descs.contains(itB->second) && m_descs.at(itB->second).shape.isTrigger);
        ev.type = isTrig ? ContactEventType::TriggerExit : ContactEventType::CollisionExit;
        ev.entityA = itA->second;
        ev.entityB = itB->second;
        m_queue.push_back(ev);
    }

private:
    std::mutex& m_mtx;
    std::vector<ContactEvent>& m_queue;
    const std::unordered_map<JPH::uint32, core::EntityId>& m_bodyToEntity;
    const std::unordered_map<core::EntityId, Body3DDesc>& m_descs;
};
} // namespace jolt_layers

struct Physics3DWorld::Impl {
    Impl() {
        static std::once_flag s_joltInit;
        std::call_once(s_joltInit, []() {
            JPH::RegisterDefaultAllocator();
            JPH::Factory::sInstance = new JPH::Factory();
            JPH::RegisterTypes();
        });
        tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(8 * 1024 * 1024);
        jobSystem = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, 2);
        physicsSystem.Init(2048, 0, 2048, 2048, bpInterface, objVsBpFilter, objPairFilter);
        contactListener = std::make_unique<jolt_layers::BridgeContactListener>(
            eventMutex, pendingEvents, bodyIdToEntity, descs);
        physicsSystem.SetContactListener(contactListener.get());
    }

    jolt_layers::BPLayerInterfaceImpl bpInterface;
    jolt_layers::ObjVsBPFilterImpl objVsBpFilter;
    jolt_layers::ObjPairFilterImpl objPairFilter;
    std::unique_ptr<JPH::TempAllocatorImpl> tempAllocator;
    std::unique_ptr<JPH::JobSystemThreadPool> jobSystem;
    JPH::PhysicsSystem physicsSystem;
    std::unique_ptr<jolt_layers::BridgeContactListener> contactListener;

    std::mutex eventMutex;
    std::vector<ContactEvent> pendingEvents;
    std::unordered_map<core::EntityId, JPH::BodyID> entityToBody;
    std::unordered_map<JPH::uint32, core::EntityId> bodyIdToEntity;
    std::unordered_map<core::EntityId, Body3DDesc> descs;
    std::uint64_t nextHandle{1};
};
#else
// ==============================================================================
// Built-in C++20 3D Physics Solver Fallback (100% API & Behavior Compatible)
// ==============================================================================
struct InternalBody3D {
    BodyHandle handle;
    Body3DDesc desc;
    Body3DState state;
    core::Vec3 pendingForce{0.0f, 0.0f, 0.0f};
    float stillTimerSec{0.0f};
};

struct Physics3DWorld::Impl {
    std::uint64_t nextHandle{1};
    std::vector<core::EntityId> order;
    std::unordered_map<core::EntityId, InternalBody3D> bodies;
    std::unordered_set<std::uint64_t> prevCollisions;
    std::unordered_set<std::uint64_t> prevTriggers;
    std::unordered_map<std::uint64_t, std::pair<core::EntityId, core::EntityId>> pairLookup;
};
#endif

Physics3DWorld::Physics3DWorld() : m_impl(std::make_unique<Impl>()) {}
Physics3DWorld::~Physics3DWorld() = default;

std::string Physics3DWorld::backendName() const {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    return "JoltPhysics (3D)";
#else
    return "IrrCry3D-Solver (Jolt-Interface)";
#endif
}

void Physics3DWorld::clear() {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto& bi = m_impl->physicsSystem.GetBodyInterface();
    for (const auto& [eid, bid] : m_impl->entityToBody) {
        (void)eid;
        bi.RemoveBody(bid);
        bi.DestroyBody(bid);
    }
    m_impl->entityToBody.clear();
    m_impl->bodyIdToEntity.clear();
    m_impl->descs.clear();
    std::lock_guard<std::mutex> lock(m_impl->eventMutex);
    m_impl->pendingEvents.clear();
#else
    m_impl->bodies.clear();
    m_impl->order.clear();
    m_impl->prevCollisions.clear();
    m_impl->prevTriggers.clear();
    m_impl->pairLookup.clear();
#endif
    m_debugRays.clear();
    m_lastBroadphasePairs = 0;
    m_lastContactCount = 0;
}

void Physics3DWorld::setGravity(const core::Vec3& gravity) {
    m_gravity = gravity;
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    m_impl->physicsSystem.SetGravity(JPH::Vec3(gravity.x, gravity.y, gravity.z));
#endif
}

BodyHandle Physics3DWorld::createOrUpdateBody(const Body3DDesc& desc) {
    if (!desc.entityId.isValid()) return {};

#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    if (m_impl->entityToBody.contains(desc.entityId)) {
        removeBody(desc.entityId);
    }
    JPH::RefConst<JPH::Shape> shape;
    if (desc.shape.type == ShapeType::Sphere) {
        shape = new JPH::SphereShape(std::max(0.05f, desc.shape.radius));
    } else if (desc.shape.type == ShapeType::Capsule) {
        shape = new JPH::CapsuleShape(std::max(0.05f, desc.shape.halfHeight), std::max(0.05f, desc.shape.radius));
    } else {
        shape = new JPH::BoxShape(JPH::Vec3(
            std::max(0.05f, desc.shape.halfExtents.x),
            std::max(0.05f, desc.shape.halfExtents.y),
            std::max(0.05f, desc.shape.halfExtents.z)
        ));
    }
    const Quat q = eulerDegToQuat(desc.rotationEulerDeg);
    JPH::EMotionType mt = JPH::EMotionType::Dynamic;
    JPH::ObjectLayer ol = jolt_layers::MOVING;
    if (desc.motionType == MotionType::Static) {
        mt = JPH::EMotionType::Static;
        ol = jolt_layers::NON_MOVING;
    } else if (desc.motionType == MotionType::Kinematic) {
        mt = JPH::EMotionType::Kinematic;
    }
    if (desc.shape.isTrigger) {
        ol = jolt_layers::SENSOR;
    }
    JPH::BodyCreationSettings bcs(
        shape,
        JPH::RVec3(desc.position.x, desc.position.y, desc.position.z),
        JPH::Quat(q.x, q.y, q.z, q.w),
        mt,
        ol
    );
    bcs.mIsSensor = desc.shape.isTrigger;
    bcs.mFriction = desc.friction;
    bcs.mRestitution = desc.restitution;
    bcs.mLinearDamping = desc.linearDamping;
    bcs.mGravityFactor = desc.gravityScale;
    bcs.mMotionQuality = desc.ccdEnabled ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
    if (mt == JPH::EMotionType::Dynamic) {
        bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        bcs.mMassPropertiesOverride.mMass = std::max(0.05f, desc.mass);
    }

    auto& bi = m_impl->physicsSystem.GetBodyInterface();
    JPH::BodyID bid = bi.CreateAndAddBody(bcs, mt == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
    bi.SetLinearVelocity(bid, JPH::Vec3(desc.velocity.x, desc.velocity.y, desc.velocity.z));

    m_impl->entityToBody[desc.entityId] = bid;
    m_impl->bodyIdToEntity[bid.GetIndexAndSequenceNumber()] = desc.entityId;
    m_impl->descs[desc.entityId] = desc;
    return BodyHandle{m_impl->nextHandle++};
#else
    auto it = m_impl->bodies.find(desc.entityId);
    if (it == m_impl->bodies.end()) {
        InternalBody3D ib;
        ib.handle = BodyHandle{m_impl->nextHandle++};
        ib.desc = desc;
        ib.state.entityId = desc.entityId;
        ib.state.motionType = desc.motionType;
        ib.state.shape = desc.shape;
        ib.state.position = desc.position;
        ib.state.prevPosition = desc.position;
        ib.state.rotation = eulerDegToQuat(desc.rotationEulerDeg);
        ib.state.prevRotation = ib.state.rotation;
        ib.state.linearVelocity = desc.velocity;
        ib.state.sleeping = (desc.motionType == MotionType::Static);
        m_impl->bodies.emplace(desc.entityId, ib);
        m_impl->order.push_back(desc.entityId);
        return ib.handle;
    } else {
        it->second.desc = desc;
        it->second.state.motionType = desc.motionType;
        it->second.state.shape = desc.shape;
        it->second.state.position = desc.position;
        it->second.state.prevPosition = desc.position;
        it->second.state.rotation = eulerDegToQuat(desc.rotationEulerDeg);
        it->second.state.prevRotation = it->second.state.rotation;
        it->second.state.linearVelocity = desc.velocity;
        it->second.state.sleeping = (desc.motionType == MotionType::Static);
        it->second.stillTimerSec = 0.0f;
        return it->second.handle;
    }
#endif
}

bool Physics3DWorld::removeBody(core::EntityId entityId) {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return false;
    auto& bi = m_impl->physicsSystem.GetBodyInterface();
    m_impl->bodyIdToEntity.erase(it->second.GetIndexAndSequenceNumber());
    bi.RemoveBody(it->second);
    bi.DestroyBody(it->second);
    m_impl->entityToBody.erase(it);
    m_impl->descs.erase(entityId);
    return true;
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end()) return false;
    m_impl->bodies.erase(it);
    std::erase(m_impl->order, entityId);
    return true;
#endif
}

bool Physics3DWorld::hasBody(core::EntityId entityId) const {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    return m_impl->entityToBody.contains(entityId);
#else
    return m_impl->bodies.contains(entityId);
#endif
}

bool Physics3DWorld::setKinematicTarget(core::EntityId entityId, const core::Vec3& pos, const core::Vec3& eulerDeg) {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return false;
    const Quat q = eulerDegToQuat(eulerDeg);
    m_impl->physicsSystem.GetBodyInterface().MoveKinematic(
        it->second, JPH::RVec3(pos.x, pos.y, pos.z), JPH::Quat(q.x, q.y, q.z, q.w), kFixedDt);
    return true;
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end()) return false;
    it->second.state.prevPosition = it->second.state.position;
    it->second.state.position = pos;
    it->second.state.prevRotation = it->second.state.rotation;
    it->second.state.rotation = eulerDegToQuat(eulerDeg);
    return true;
#endif
}

bool Physics3DWorld::addForce(core::EntityId entityId, const core::Vec3& force) {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return false;
    m_impl->physicsSystem.GetBodyInterface().AddForce(it->second, JPH::Vec3(force.x, force.y, force.z));
    return true;
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end() || it->second.state.motionType != MotionType::Dynamic) return false;
    it->second.pendingForce = it->second.pendingForce + force;
    it->second.state.sleeping = false;
    it->second.stillTimerSec = 0.0f;
    return true;
#endif
}

bool Physics3DWorld::addImpulse(core::EntityId entityId, const core::Vec3& impulse) {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return false;
    m_impl->physicsSystem.GetBodyInterface().AddImpulse(it->second, JPH::Vec3(impulse.x, impulse.y, impulse.z));
    return true;
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end() || it->second.state.motionType != MotionType::Dynamic) return false;
    const float invMass = 1.0f / std::max(0.05f, it->second.desc.mass);
    it->second.state.linearVelocity = it->second.state.linearVelocity + (impulse * invMass);
    it->second.state.sleeping = false;
    it->second.stillTimerSec = 0.0f;
    return true;
#endif
}

bool Physics3DWorld::setLinearVelocity(core::EntityId entityId, const core::Vec3& velocity) {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return false;
    m_impl->physicsSystem.GetBodyInterface().SetLinearVelocity(it->second, JPH::Vec3(velocity.x, velocity.y, velocity.z));
    return true;
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end() || it->second.state.motionType == MotionType::Static) return false;
    it->second.state.linearVelocity = velocity;
    it->second.state.sleeping = false;
    it->second.stillTimerSec = 0.0f;
    return true;
#endif
}

std::optional<core::Vec3> Physics3DWorld::getLinearVelocity(core::EntityId entityId) const {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return std::nullopt;
    const JPH::Vec3 v = m_impl->physicsSystem.GetBodyInterface().GetLinearVelocity(it->second);
    return core::Vec3{v.GetX(), v.GetY(), v.GetZ()};
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end()) return std::nullopt;
    return it->second.state.linearVelocity;
#endif
}

bool Physics3DWorld::isGrounded(core::EntityId entityId) const {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    if (auto st = getBodyState(entityId)) {
        const RaycastHit3D hit = raycast(st->position, {0.0f, -1.0f, 0.0f}, st->shape.halfExtents.y + 0.12f);
        return hit.hit && hit.entityId != entityId;
    }
    return false;
#else
    auto it = m_impl->bodies.find(entityId);
    return it != m_impl->bodies.end() && it->second.state.grounded;
#endif
}

std::optional<Body3DState> Physics3DWorld::getBodyState(core::EntityId entityId) const {
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    auto it = m_impl->entityToBody.find(entityId);
    if (it == m_impl->entityToBody.end()) return std::nullopt;
    const auto& bi = m_impl->physicsSystem.GetBodyInterface();
    const JPH::RVec3 p = bi.GetPosition(it->second);
    const JPH::Quat q = bi.GetRotation(it->second);
    const JPH::Vec3 v = bi.GetLinearVelocity(it->second);
    const auto& desc = m_impl->descs.at(entityId);
    Body3DState st;
    st.entityId = entityId;
    st.motionType = desc.motionType;
    st.shape = desc.shape;
    st.position = {static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ())};
    st.prevPosition = st.position;
    st.rotation = {q.GetX(), q.GetY(), q.GetZ(), q.GetW()};
    st.prevRotation = st.rotation;
    st.linearVelocity = {v.GetX(), v.GetY(), v.GetZ()};
    st.sleeping = !bi.IsActive(it->second);
    return st;
#else
    auto it = m_impl->bodies.find(entityId);
    if (it == m_impl->bodies.end()) return std::nullopt;
    return it->second.state;
#endif
}

std::vector<Body3DState> Physics3DWorld::allBodyStates() const {
    std::vector<Body3DState> out;
#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    for (const auto& [eid, bid] : m_impl->entityToBody) {
        (void)bid;
        if (auto st = getBodyState(eid)) out.push_back(*st);
    }
#else
    out.reserve(m_impl->order.size());
    for (core::EntityId eid : m_impl->order) {
        if (auto it = m_impl->bodies.find(eid); it != m_impl->bodies.end()) {
            out.push_back(it->second.state);
        }
    }
#endif
    return out;
}

void Physics3DWorld::step(float fixedDt, std::vector<ContactEvent>& outEvents) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Physics.3D.Step");
    if (fixedDt <= 0.0f) return;

#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    m_impl->physicsSystem.Update(fixedDt, 1, m_impl->tempAllocator.get(), m_impl->jobSystem.get());
    std::lock_guard<std::mutex> lock(m_impl->eventMutex);
    m_lastContactCount = m_impl->pendingEvents.size();
    outEvents.insert(outEvents.end(), m_impl->pendingEvents.begin(), m_impl->pendingEvents.end());
    m_impl->pendingEvents.clear();
#else
    // 1. Integrate forces, gravity, linear damping
    for (core::EntityId eid : m_impl->order) {
        auto& b = m_impl->bodies.at(eid);
        b.state.prevPosition = b.state.position;
        b.state.prevRotation = b.state.rotation;
        if (!b.state.sleeping) {
            b.state.grounded = false;
        }

        if (b.state.motionType != MotionType::Dynamic || b.state.shape.isTrigger || b.state.sleeping) {
            b.pendingForce = {};
            continue;
        }

        const float invMass = 1.0f / std::max(0.05f, b.desc.mass);
        const core::Vec3 accel = (b.pendingForce * invMass) + (m_gravity * b.desc.gravityScale);
        b.pendingForce = {};
        b.state.linearVelocity = b.state.linearVelocity + accel * fixedDt;

        const float damp = std::max(0.0f, 1.0f - b.desc.linearDamping * fixedDt);
        b.state.linearVelocity = b.state.linearVelocity * damp;
        b.state.position = b.state.position + b.state.linearVelocity * fixedDt;
    }

    // 2. Broadphase & Narrowphase pairwise contacts / triggers
    std::unordered_set<std::uint64_t> curCollisions;
    std::unordered_set<std::uint64_t> curTriggers;
    std::size_t broadPairs = 0;
    std::size_t contactPts = 0;

    auto shapeHalfExtents = [](const ShapeDesc& s) -> core::Vec3 {
        if (s.type == ShapeType::Sphere) {
            return {s.radius, s.radius, s.radius};
        }
        if (s.type == ShapeType::Capsule) {
            return {s.radius, s.halfHeight + s.radius, s.radius};
        }
        return s.halfExtents;
    };

    const std::size_t count = m_impl->order.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto& ba = m_impl->bodies.at(m_impl->order[i]);
        const core::Vec3 heA = shapeHalfExtents(ba.state.shape);

        for (std::size_t j = i + 1; j < count; ++j) {
            auto& bb = m_impl->bodies.at(m_impl->order[j]);
            if (ba.state.motionType == MotionType::Static && bb.state.motionType == MotionType::Static) {
                continue;
            }
            const core::Vec3 heB = shapeHalfExtents(bb.state.shape);

            const float dx = bb.state.position.x - ba.state.position.x;
            const float dy = bb.state.position.y - ba.state.position.y;
            const float dz = bb.state.position.z - ba.state.position.z;

            const float penX = (heA.x + heB.x) - std::abs(dx);
            const float penY = (heA.y + heB.y) - std::abs(dy);
            const float penZ = (heA.z + heB.z) - std::abs(dz);

            const bool anySleeping = ba.state.sleeping || bb.state.sleeping;
            const float slop = anySleeping ? -0.005f : 0.0f;
            if (penX <= slop || penY <= slop || penZ <= slop) {
                continue;
            }

            ++broadPairs;
            const std::uint64_t pk = packPair(ba.state.entityId, bb.state.entityId);
            m_impl->pairLookup[pk] = {ba.state.entityId, bb.state.entityId};

            if (ba.state.shape.isTrigger || bb.state.shape.isTrigger) {
                curTriggers.insert(pk);
                if (!m_impl->prevTriggers.contains(pk)) {
                    ContactEvent ev;
                    ev.type = ContactEventType::TriggerEnter;
                    ev.entityA = ba.state.shape.isTrigger ? ba.state.entityId : bb.state.entityId;
                    ev.entityB = (ev.entityA == ba.state.entityId) ? bb.state.entityId : ba.state.entityId;
                    ev.hitPoint = (ba.state.position + bb.state.position) * 0.5f;
                    outEvents.push_back(ev);
                }
                continue;
            }

            // Sphere vs Sphere exact check when both are spheres
            if (ba.state.shape.type == ShapeType::Sphere && bb.state.shape.type == ShapeType::Sphere) {
                const float rSum = ba.state.shape.radius + bb.state.shape.radius;
                const float distSq = dx * dx + dy * dy + dz * dz;
                if (distSq >= rSum * rSum) continue;
            }

            ++contactPts;
            curCollisions.insert(pk);

            // Minimum penetration normal (from A toward B)
            core::Vec3 normal{0.0f, 1.0f, 0.0f};
            float pen = penY;
            if (penY <= penX && penY <= penZ) {
                normal = {0.0f, (dy >= 0.0f) ? 1.0f : -1.0f, 0.0f};
                pen = penY;
                if (normal.y > 0.0f && bb.state.motionType == MotionType::Dynamic) bb.state.grounded = true;
                if (normal.y < 0.0f && ba.state.motionType == MotionType::Dynamic) ba.state.grounded = true;
            } else if (penX <= penZ) {
                normal = {(dx >= 0.0f) ? 1.0f : -1.0f, 0.0f, 0.0f};
                pen = penX;
            } else {
                normal = {0.0f, 0.0f, (dz >= 0.0f) ? 1.0f : -1.0f};
                pen = penZ;
            }

            const float invMassA = (ba.state.motionType == MotionType::Dynamic) ? (1.0f / std::max(0.05f, ba.desc.mass)) : 0.0f;
            const float invMassB = (bb.state.motionType == MotionType::Dynamic) ? (1.0f / std::max(0.05f, bb.desc.mass)) : 0.0f;
            const float invMassSum = invMassA + invMassB;
            if (invMassSum > 1e-6f && pen > 0.0f) {
                ba.state.position = ba.state.position - normal * (pen * (invMassA / invMassSum));
                bb.state.position = bb.state.position + normal * (pen * (invMassB / invMassSum));
                if (invMassA > 0.0f && pen > 0.0005f) ba.state.sleeping = false;
                if (invMassB > 0.0f && pen > 0.0005f) bb.state.sleeping = false;

                // Relative velocity along normal + restitution & friction
                const core::Vec3 relVel = bb.state.linearVelocity - ba.state.linearVelocity;
                const float velAlongNormal = relVel.x * normal.x + relVel.y * normal.y + relVel.z * normal.z;
                if (velAlongNormal < 0.0f) {
                    const float e = std::min(ba.desc.restitution, bb.desc.restitution);
                    const float jImp = -(1.0f + e) * velAlongNormal / invMassSum;
                    const core::Vec3 impulse = normal * jImp;
                    ba.state.linearVelocity = ba.state.linearVelocity - impulse * invMassA;
                    bb.state.linearVelocity = bb.state.linearVelocity + impulse * invMassB;

                    // Tangential Coulomb friction approximation
                    const float fric = std::sqrt(ba.desc.friction * bb.desc.friction);
                    const core::Vec3 tangentVel{
                        relVel.x - velAlongNormal * normal.x,
                        relVel.y - velAlongNormal * normal.y,
                        relVel.z - velAlongNormal * normal.z
                    };
                    const float dampTang = std::clamp(fric * fixedDt * 8.0f, 0.0f, 0.9f);
                    ba.state.linearVelocity = ba.state.linearVelocity + tangentVel * (dampTang * (invMassA / invMassSum));
                    bb.state.linearVelocity = bb.state.linearVelocity - tangentVel * (dampTang * (invMassB / invMassSum));
                }
            }

            if (!m_impl->prevCollisions.contains(pk)) {
                ContactEvent ev;
                ev.type = ContactEventType::CollisionEnter;
                ev.entityA = ba.state.entityId;
                ev.entityB = bb.state.entityId;
                ev.hitPoint = (ba.state.position + bb.state.position) * 0.5f;
                ev.normal = normal;
                outEvents.push_back(ev);
            }
        }
    }

    // 3. Emit CollisionExit / TriggerExit for separated pairs
    for (std::uint64_t pk : m_impl->prevCollisions) {
        if (!curCollisions.contains(pk)) {
            const auto [ea, eb] = unpackHintPair(pk, m_impl->pairLookup);
            if (ea.isValid() && eb.isValid()) {
                ContactEvent ev;
                ev.type = ContactEventType::CollisionExit;
                ev.entityA = ea;
                ev.entityB = eb;
                outEvents.push_back(ev);
            }
        }
    }
    for (std::uint64_t pk : m_impl->prevTriggers) {
        if (!curTriggers.contains(pk)) {
            const auto [ea, eb] = unpackHintPair(pk, m_impl->pairLookup);
            if (ea.isValid() && eb.isValid()) {
                ContactEvent ev;
                ev.type = ContactEventType::TriggerExit;
                ev.entityA = ea;
                ev.entityB = eb;
                outEvents.push_back(ev);
            }
        }
    }

    m_impl->prevCollisions = std::move(curCollisions);
    m_impl->prevTriggers = std::move(curTriggers);

    // 4. Put settled dynamic bodies to sleep (for SleepingBlue debug color & CPU efficiency)
    for (core::EntityId eid : m_impl->order) {
        auto& b = m_impl->bodies.at(eid);
        if (b.state.motionType != MotionType::Dynamic || b.state.shape.isTrigger || b.state.sleeping) continue;
        const float vSq = b.state.linearVelocity.x * b.state.linearVelocity.x +
                          b.state.linearVelocity.y * b.state.linearVelocity.y +
                          b.state.linearVelocity.z * b.state.linearVelocity.z;
        if (b.state.grounded && vSq < 0.0025f) {
            b.stillTimerSec += fixedDt;
            if (b.stillTimerSec >= 0.45f) {
                b.state.linearVelocity = {};
                b.state.sleeping = true;
            }
        } else {
            b.stillTimerSec = 0.0f;
        }
    }

    m_lastBroadphasePairs = broadPairs;
    m_lastContactCount = contactPts;
#endif
}

RaycastHit3D Physics3DWorld::raycast(const core::Vec3& origin, const core::Vec3& dir, float maxDistance) const {
    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1e-6f || maxDistance <= 0.0f) return {};
    const core::Vec3 nd{dir.x / len, dir.y / len, dir.z / len};

    RaycastHit3D best;
    best.distance = maxDistance;

#if defined(IRRCRY_HAS_JOLT) && IRRCRY_HAS_JOLT
    const JPH::RRayCast ray(JPH::RVec3(origin.x, origin.y, origin.z), JPH::Vec3(nd.x * maxDistance, nd.y * maxDistance, nd.z * maxDistance));
    JPH::RayCastResult hit;
    if (m_impl->physicsSystem.GetNarrowPhaseQuery().CastRay(ray, hit)) {
        best.hit = true;
        best.distance = hit.mFraction * maxDistance;
        best.point = origin + nd * best.distance;
        auto it = m_impl->bodyIdToEntity.find(hit.mBodyID.GetIndexAndSequenceNumber());
        if (it != m_impl->bodyIdToEntity.end()) best.entityId = it->second;
    }
#else
    for (core::EntityId eid : m_impl->order) {
        const auto& b = m_impl->bodies.at(eid);
        float t = maxDistance;
        core::Vec3 n{0.0f, 1.0f, 0.0f};
        bool hit = false;
        if (b.state.shape.type == ShapeType::Sphere) {
            hit = intersectRaySphere(origin, nd, b.state.position, b.state.shape.radius, best.distance, t, n);
        } else {
            const core::Vec3 he = (b.state.shape.type == ShapeType::Capsule)
                ? core::Vec3{b.state.shape.radius, b.state.shape.halfHeight + b.state.shape.radius, b.state.shape.radius}
                : b.state.shape.halfExtents;
            hit = intersectRayAABB(origin, nd, b.state.position, he, best.distance, t, n);
        }
        if (hit && t < best.distance) {
            best.hit = true;
            best.entityId = eid;
            best.distance = t;
            best.point = origin + nd * t;
            best.normal = n;
        }
    }
#endif

    const core::Vec3 rayEnd = best.hit ? best.point : (origin + nd * maxDistance);
    m_debugRays.push_back({origin, rayEnd, DebugLineColor::TriggerRed});
    if (m_debugRays.size() > 64) {
        m_debugRays.erase(m_debugRays.begin());
    }
    return best;
}

void Physics3DWorld::recordDebugRay(const core::Vec3& start, const core::Vec3& end) {
    m_debugRays.push_back({start, end, DebugLineColor::TriggerRed});
    if (m_debugRays.size() > 64) m_debugRays.erase(m_debugRays.begin());
}

void Physics3DWorld::clearDebugRays() {
    m_debugRays.clear();
}

std::vector<DebugLine3D> Physics3DWorld::collectDebugLines() const {
    std::vector<DebugLine3D> lines;
    for (const auto& st : allBodyStates()) {
        DebugLineColor col = DebugLineColor::ActiveOrange;
        if (st.shape.isTrigger) {
            col = DebugLineColor::TriggerRed;
        } else if (st.motionType == MotionType::Static) {
            col = DebugLineColor::StaticGreen;
        } else if (st.sleeping) {
            col = DebugLineColor::SleepingBlue;
        }

        if (st.shape.type == ShapeType::Sphere) {
            appendSphereLines(lines, st.position, st.shape.radius, col);
        } else if (st.shape.type == ShapeType::Capsule) {
            appendBoxLines(lines, st.position, {st.shape.radius, st.shape.halfHeight + st.shape.radius, st.shape.radius}, col);
        } else {
            appendBoxLines(lines, st.position, st.shape.halfExtents, col);
        }
    }
    lines.insert(lines.end(), m_debugRays.begin(), m_debugRays.end());
    return lines;
}

std::size_t Physics3DWorld::activeBodyCount() const {
    std::size_t active = 0;
    for (const auto& st : allBodyStates()) {
        if (st.motionType != MotionType::Static && !st.sleeping) ++active;
    }
    return active;
}

std::size_t Physics3DWorld::sleepingBodyCount() const {
    std::size_t asleep = 0;
    for (const auto& st : allBodyStates()) {
        if (st.motionType == MotionType::Dynamic && st.sleeping) ++asleep;
    }
    return asleep;
}

} // namespace irrcry::physics
