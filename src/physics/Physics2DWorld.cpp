#include "physics/Physics2DWorld.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
#include <box2d/box2d.h>

// Box2D reorganized two definition structs in v3.1.0: b2BodyDef::fixedRotation
// became b2MotionLocks (angularZ) and b2ShapeDef friction/restitution moved into
// b2SurfaceMaterial. Box2D 3.x ships no compile-time version macros usable in
// #if (version info is runtime-only via b2GetVersion()), so the build system
// detects the installed API layout with a configure-time probe
// (cmake/Dependencies/Box2D.cmake) and passes IRRCRY_BOX2D_AT_LEAST_3_1=0/1.
// Undefined (fallback solver builds) means the pinned v3.0 layout.
#ifndef IRRCRY_BOX2D_AT_LEAST_3_1
#define IRRCRY_BOX2D_AT_LEAST_3_1 0
#endif
#endif

namespace irrcry::physics {

namespace {

#if !(defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D)
std::uint64_t pack2DPair(core::Node2DId a, core::Node2DId b) noexcept {
    const std::uint64_t lo = std::min(a.value, b.value);
    const std::uint64_t hi = std::max(a.value, b.value);
    return (lo << 32) ^ hi;
}
#endif

} // namespace

#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
// ==============================================================================
// Box2D v3 Backend Implementation (IRRCRY_HAS_BOX2D=1, 1 m = 32 px)
// ==============================================================================
struct Physics2DWorld::Impl {
    Impl() {
        b2WorldDef def = b2DefaultWorldDef();
        def.gravity = {0.0f, 980.0f * kMetersPerPixel};
        worldId = b2CreateWorld(&def);
    }
    ~Impl() {
        if (B2_IS_NON_NULL(worldId)) b2DestroyWorld(worldId);
    }

    b2WorldId worldId{b2_nullWorldId};
    std::unordered_map<core::Node2DId, b2BodyId> nodeToBody;
    std::unordered_map<core::Node2DId, Body2DDesc> descs;
    std::uint64_t nextHandle{1};
};
#else
// ==============================================================================
// Built-in Meter-Scaled C++20 2D Physics Solver (1 m = 32 px)
// ==============================================================================
struct InternalBody2D {
    BodyHandle handle;
    Body2DDesc desc;
    core::Vec2 posM;
    core::Vec2 prevPosM;
    core::Vec2 velM;
    float rotDeg{0.0f};
    float prevRotDeg{0.0f};
    bool sleeping{false};
    bool grounded{false};
    float stillTimerSec{0.0f};
};

struct Physics2DWorld::Impl {
    std::uint64_t nextHandle{1};
    std::vector<core::Node2DId> order;
    std::unordered_map<core::Node2DId, InternalBody2D> bodies;
    std::unordered_set<std::uint64_t> prevCollisions;
    std::unordered_set<std::uint64_t> prevTriggers;
    std::unordered_map<std::uint64_t, std::pair<core::Node2DId, core::Node2DId>> pairLookup;
};
#endif

Physics2DWorld::Physics2DWorld() : m_impl(std::make_unique<Impl>()) {}
Physics2DWorld::~Physics2DWorld() = default;

std::string Physics2DWorld::backendName() const {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    return "Box2D v3 (2D, 32px/m)";
#else
    return "IrrCry2D-Solver (Box2D-Meter-Scale)";
#endif
}

void Physics2DWorld::clear() {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    for (const auto& [nid, bid] : m_impl->nodeToBody) {
        (void)nid;
        b2DestroyBody(bid);
    }
    m_impl->nodeToBody.clear();
    m_impl->descs.clear();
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

void Physics2DWorld::setGravityPx(const core::Vec2& gravityPxPerSecSq) {
    m_gravityPx = gravityPxPerSecSq;
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    b2World_SetGravity(m_impl->worldId, {gravityPxPerSecSq.x * kMetersPerPixel, gravityPxPerSecSq.y * kMetersPerPixel});
#endif
}

BodyHandle Physics2DWorld::createOrUpdateBody(const Body2DDesc& desc) {
    if (!desc.nodeId.isValid()) return {};

#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    if (m_impl->nodeToBody.contains(desc.nodeId)) {
        removeBody(desc.nodeId);
    }
    b2BodyDef bdef = b2DefaultBodyDef();
    if (desc.motionType == MotionType::Static) bdef.type = b2_staticBody;
    else if (desc.motionType == MotionType::Kinematic) bdef.type = b2_kinematicBody;
    else bdef.type = b2_dynamicBody;

    bdef.position = {desc.positionPx.x * kMetersPerPixel, desc.positionPx.y * kMetersPerPixel};
    bdef.linearVelocity = {desc.velocityPx.x * kMetersPerPixel, desc.velocityPx.y * kMetersPerPixel};
    bdef.gravityScale = desc.gravityScale;
    bdef.linearDamping = desc.linearDamping;
#if IRRCRY_BOX2D_AT_LEAST_3_1
    bdef.motionLocks.angularZ = desc.fixedRotation;
#else
    bdef.fixedRotation = desc.fixedRotation;
#endif
    bdef.isBullet = desc.ccdEnabled;

    b2BodyId bid = b2CreateBody(m_impl->worldId, &bdef);
    b2ShapeDef sdef = b2DefaultShapeDef();
#if IRRCRY_BOX2D_AT_LEAST_3_1
    sdef.material.friction = desc.friction;
    sdef.material.restitution = desc.restitution;
#else
    sdef.friction = desc.friction;
    sdef.restitution = desc.restitution;
#endif
    sdef.isSensor = desc.shape.isTrigger;
    sdef.density = std::max(0.1f, desc.mass);

    if (desc.shape.type == ShapeType::Circle2D) {
        b2Circle circle{{0.0f, 0.0f}, std::max(0.1f, desc.shape.halfExtents2D.x * kMetersPerPixel)};
        b2CreateCircleShape(bid, &sdef, &circle);
    } else {
        b2Polygon box = b2MakeBox(
            std::max(0.1f, desc.shape.halfExtents2D.x * kMetersPerPixel),
            std::max(0.1f, desc.shape.halfExtents2D.y * kMetersPerPixel)
        );
        b2CreatePolygonShape(bid, &sdef, &box);
    }

    m_impl->nodeToBody[desc.nodeId] = bid;
    m_impl->descs[desc.nodeId] = desc;
    return BodyHandle{m_impl->nextHandle++};
#else
    auto it = m_impl->bodies.find(desc.nodeId);
    const core::Vec2 posM = desc.positionPx * kMetersPerPixel;
    const core::Vec2 velM = desc.velocityPx * kMetersPerPixel;
    if (it == m_impl->bodies.end()) {
        InternalBody2D b;
        b.handle = BodyHandle{m_impl->nextHandle++};
        b.desc = desc;
        b.posM = posM;
        b.prevPosM = posM;
        b.velM = velM;
        b.rotDeg = desc.rotationDeg;
        b.prevRotDeg = desc.rotationDeg;
        b.sleeping = (desc.motionType == MotionType::Static);
        m_impl->bodies.emplace(desc.nodeId, b);
        m_impl->order.push_back(desc.nodeId);
        return b.handle;
    } else {
        it->second.desc = desc;
        it->second.posM = posM;
        it->second.prevPosM = posM;
        it->second.velM = velM;
        it->second.rotDeg = desc.rotationDeg;
        it->second.prevRotDeg = desc.rotationDeg;
        it->second.sleeping = (desc.motionType == MotionType::Static);
        it->second.stillTimerSec = 0.0f;
        return it->second.handle;
    }
#endif
}

bool Physics2DWorld::removeBody(core::Node2DId nodeId) {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    auto it = m_impl->nodeToBody.find(nodeId);
    if (it == m_impl->nodeToBody.end()) return false;
    b2DestroyBody(it->second);
    m_impl->nodeToBody.erase(it);
    m_impl->descs.erase(nodeId);
    return true;
#else
    auto it = m_impl->bodies.find(nodeId);
    if (it == m_impl->bodies.end()) return false;
    m_impl->bodies.erase(it);
    std::erase(m_impl->order, nodeId);
    return true;
#endif
}

bool Physics2DWorld::hasBody(core::Node2DId nodeId) const {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    return m_impl->nodeToBody.contains(nodeId);
#else
    return m_impl->bodies.contains(nodeId);
#endif
}

bool Physics2DWorld::setKinematicTarget(core::Node2DId nodeId, const core::Vec2& posPx, float rotDeg) {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    auto it = m_impl->nodeToBody.find(nodeId);
    if (it == m_impl->nodeToBody.end()) return false;
    constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;
    b2Body_SetTransform(it->second, {posPx.x * kMetersPerPixel, posPx.y * kMetersPerPixel}, b2MakeRot(rotDeg * kDeg2Rad));
    return true;
#else
    auto it = m_impl->bodies.find(nodeId);
    if (it == m_impl->bodies.end()) return false;
    it->second.prevPosM = it->second.posM;
    it->second.posM = posPx * kMetersPerPixel;
    it->second.prevRotDeg = it->second.rotDeg;
    it->second.rotDeg = rotDeg;
    return true;
#endif
}

bool Physics2DWorld::applyLinearImpulse(core::Node2DId nodeId, const core::Vec2& impulsePx) {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    auto it = m_impl->nodeToBody.find(nodeId);
    if (it == m_impl->nodeToBody.end()) return false;
    b2Body_ApplyLinearImpulseToCenter(it->second, {impulsePx.x * kMetersPerPixel, impulsePx.y * kMetersPerPixel}, true);
    return true;
#else
    auto it = m_impl->bodies.find(nodeId);
    if (it == m_impl->bodies.end() || it->second.desc.motionType != MotionType::Dynamic) return false;
    const float invMass = 1.0f / std::max(0.05f, it->second.desc.mass);
    it->second.velM = it->second.velM + (impulsePx * kMetersPerPixel) * invMass;
    it->second.sleeping = false;
    it->second.stillTimerSec = 0.0f;
    return true;
#endif
}

bool Physics2DWorld::setVelocity(core::Node2DId nodeId, const core::Vec2& velPxPerSec) {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    auto it = m_impl->nodeToBody.find(nodeId);
    if (it == m_impl->nodeToBody.end()) return false;
    b2Body_SetLinearVelocity(it->second, {velPxPerSec.x * kMetersPerPixel, velPxPerSec.y * kMetersPerPixel});
    return true;
#else
    auto it = m_impl->bodies.find(nodeId);
    if (it == m_impl->bodies.end() || it->second.desc.motionType == MotionType::Static) return false;
    it->second.velM = velPxPerSec * kMetersPerPixel;
    it->second.sleeping = false;
    it->second.stillTimerSec = 0.0f;
    return true;
#endif
}

std::optional<core::Vec2> Physics2DWorld::getVelocity(core::Node2DId nodeId) const {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    auto it = m_impl->nodeToBody.find(nodeId);
    if (it == m_impl->nodeToBody.end()) return std::nullopt;
    const b2Vec2 v = b2Body_GetLinearVelocity(it->second);
    return core::Vec2{v.x * kPixelsPerMeter, v.y * kPixelsPerMeter};
#else
    auto it = m_impl->bodies.find(nodeId);
    if (it == m_impl->bodies.end()) return std::nullopt;
    return it->second.velM * kPixelsPerMeter;
#endif
}

bool Physics2DWorld::isGrounded(core::Node2DId nodeId) const {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    if (auto st = getBodyState(nodeId)) {
        const float halfH = st->shape.halfExtents2D.y;
        const auto hit = raycastPx(st->positionPx, {0.0f, 1.0f}, halfH + 4.0f);
        return hit.hit && hit.nodeId != nodeId;
    }
    return false;
#else
    auto it = m_impl->bodies.find(nodeId);
    return it != m_impl->bodies.end() && it->second.grounded;
#endif
}

std::optional<Body2DState> Physics2DWorld::getBodyState(core::Node2DId nodeId) const {
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    auto it = m_impl->nodeToBody.find(nodeId);
    if (it == m_impl->nodeToBody.end()) return std::nullopt;
    const b2Vec2 p = b2Body_GetPosition(it->second);
    const b2Vec2 v = b2Body_GetLinearVelocity(it->second);
    const b2Rot r = b2Body_GetRotation(it->second);
    const auto& desc = m_impl->descs.at(nodeId);
    Body2DState st;
    st.nodeId = nodeId;
    st.motionType = desc.motionType;
    st.shape = desc.shape;
    st.positionPx = {p.x * kPixelsPerMeter, p.y * kPixelsPerMeter};
    st.prevPositionPx = st.positionPx;
    st.rotationDeg = b2Rot_GetAngle(r) * (180.0f / 3.14159265358979323846f);
    st.prevRotationDeg = st.rotationDeg;
    st.linearVelocityPx = {v.x * kPixelsPerMeter, v.y * kPixelsPerMeter};
    st.sleeping = !b2Body_IsAwake(it->second);
    return st;
#else
    auto it = m_impl->bodies.find(nodeId);
    if (it == m_impl->bodies.end()) return std::nullopt;
    const auto& b = it->second;
    Body2DState st;
    st.nodeId = nodeId;
    st.motionType = b.desc.motionType;
    st.shape = b.desc.shape;
    st.positionPx = b.posM * kPixelsPerMeter;
    st.prevPositionPx = b.prevPosM * kPixelsPerMeter;
    st.rotationDeg = b.rotDeg;
    st.prevRotationDeg = b.prevRotDeg;
    st.linearVelocityPx = b.velM * kPixelsPerMeter;
    st.sleeping = b.sleeping;
    st.grounded = b.grounded;
    return st;
#endif
}

std::vector<Body2DState> Physics2DWorld::allBodyStates() const {
    std::vector<Body2DState> out;
#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    for (const auto& [nid, bid] : m_impl->nodeToBody) {
        (void)bid;
        if (auto st = getBodyState(nid)) out.push_back(*st);
    }
#else
    out.reserve(m_impl->order.size());
    for (core::Node2DId nid : m_impl->order) {
        if (auto st = getBodyState(nid)) out.push_back(*st);
    }
#endif
    return out;
}

void Physics2DWorld::step(float fixedDt, std::vector<ContactEvent>& outEvents) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Physics.2D.Step");
    if (fixedDt <= 0.0f) return;

#if defined(IRRCRY_HAS_BOX2D) && IRRCRY_HAS_BOX2D
    b2World_Step(m_impl->worldId, fixedDt, 4);
    const b2ContactEvents ce = b2World_GetContactEvents(m_impl->worldId);
    m_lastContactCount = static_cast<std::size_t>(ce.beginCount);
    for (int i = 0; i < ce.beginCount; ++i) {
        ContactEvent ev;
        ev.type = ContactEventType::CollisionEnter;
        ev.is2D = true;
        outEvents.push_back(ev);
    }
#else
    const core::Vec2 gravityM = m_gravityPx * kMetersPerPixel;

    for (core::Node2DId nid : m_impl->order) {
        auto& b = m_impl->bodies.at(nid);
        b.prevPosM = b.posM;
        b.prevRotDeg = b.rotDeg;
        b.grounded = false;

        if (b.desc.motionType != MotionType::Dynamic || b.desc.shape.isTrigger || b.sleeping) {
            continue;
        }
        b.velM = b.velM + gravityM * (b.desc.gravityScale * fixedDt);
        const float damp = std::max(0.0f, 1.0f - b.desc.linearDamping * fixedDt);
        b.velM = b.velM * damp;
        b.posM = b.posM + b.velM * fixedDt;
    }

    std::unordered_set<std::uint64_t> curCollisions;
    std::unordered_set<std::uint64_t> curTriggers;
    std::size_t broadPairs = 0;
    std::size_t contactPts = 0;

    const std::size_t count = m_impl->order.size();
    for (std::size_t i = 0; i < count; ++i) {
        auto& ba = m_impl->bodies.at(m_impl->order[i]);
        const core::Vec2 heAM = ba.desc.shape.halfExtents2D * kMetersPerPixel;

        for (std::size_t j = i + 1; j < count; ++j) {
            auto& bb = m_impl->bodies.at(m_impl->order[j]);
            if (ba.desc.motionType == MotionType::Static && bb.desc.motionType == MotionType::Static) continue;

            const core::Vec2 heBM = bb.desc.shape.halfExtents2D * kMetersPerPixel;
            const float dx = bb.posM.x - ba.posM.x;
            const float dy = bb.posM.y - ba.posM.y;
            const float penX = (heAM.x + heBM.x) - std::abs(dx);
            const float penY = (heAM.y + heBM.y) - std::abs(dy);

            if (penX <= 0.0f || penY <= 0.0f) continue;

            ++broadPairs;
            const std::uint64_t pk = pack2DPair(ba.desc.nodeId, bb.desc.nodeId);
            m_impl->pairLookup[pk] = {ba.desc.nodeId, bb.desc.nodeId};

            if (ba.desc.shape.isTrigger || bb.desc.shape.isTrigger) {
                curTriggers.insert(pk);
                if (!m_impl->prevTriggers.contains(pk)) {
                    ContactEvent ev;
                    ev.type = ContactEventType::TriggerEnter;
                    ev.is2D = true;
                    ev.node2DA = ba.desc.shape.isTrigger ? ba.desc.nodeId : bb.desc.nodeId;
                    ev.node2DB = (ev.node2DA == ba.desc.nodeId) ? bb.desc.nodeId : ba.desc.nodeId;
                    outEvents.push_back(ev);
                }
                continue;
            }

            // Handle One-Way 2D Platforms (block only falling dynamic bodies coming from above!)
            if (ba.desc.shape.oneWay2D && bb.desc.motionType == MotionType::Dynamic) {
                const float prevFeetM = bb.prevPosM.y + heBM.y;
                const float topM = ba.posM.y - heAM.y;
                if (bb.velM.y < 0.0f || prevFeetM > topM + 6.0f * kMetersPerPixel) {
                    continue;
                }
            }
            if (bb.desc.shape.oneWay2D && ba.desc.motionType == MotionType::Dynamic) {
                const float prevFeetM = ba.prevPosM.y + heAM.y;
                const float topM = bb.posM.y - heBM.y;
                if (ba.velM.y < 0.0f || prevFeetM > topM + 6.0f * kMetersPerPixel) {
                    continue;
                }
            }

            ++contactPts;
            curCollisions.insert(pk);

            core::Vec2 normal{0.0f, 1.0f};
            float pen = penY;
            if (penY <= penX) {
                normal = {0.0f, (dy >= 0.0f) ? 1.0f : -1.0f};
                pen = penY;
                // In +Y down coords, if normal pushes A upwards (normal.y > 0 means B below A) -> A is grounded
                if (normal.y > 0.0f && ba.desc.motionType == MotionType::Dynamic) ba.grounded = true;
                if (normal.y < 0.0f && bb.desc.motionType == MotionType::Dynamic) bb.grounded = true;
            } else {
                normal = {(dx >= 0.0f) ? 1.0f : -1.0f, 0.0f};
                pen = penX;
            }

            const float invMassA = (ba.desc.motionType == MotionType::Dynamic) ? (1.0f / std::max(0.05f, ba.desc.mass)) : 0.0f;
            const float invMassB = (bb.desc.motionType == MotionType::Dynamic) ? (1.0f / std::max(0.05f, bb.desc.mass)) : 0.0f;
            const float invSum = invMassA + invMassB;
            if (invSum > 1e-6f) {
                ba.posM = ba.posM - normal * (pen * (invMassA / invSum));
                bb.posM = bb.posM + normal * (pen * (invMassB / invSum));

                const core::Vec2 relVel = bb.velM - ba.velM;
                const float vn = relVel.x * normal.x + relVel.y * normal.y;
                if (vn < 0.0f) {
                    const float e = std::min(ba.desc.restitution, bb.desc.restitution);
                    const float jImp = -(1.0f + e) * vn / invSum;
                    ba.velM = ba.velM - normal * (jImp * invMassA);
                    bb.velM = bb.velM + normal * (jImp * invMassB);
                }
            }

            if (!m_impl->prevCollisions.contains(pk)) {
                ContactEvent ev;
                ev.type = ContactEventType::CollisionEnter;
                ev.is2D = true;
                ev.node2DA = ba.desc.nodeId;
                ev.node2DB = bb.desc.nodeId;
                ev.hitPoint = {(ba.posM.x + bb.posM.x) * 0.5f * kPixelsPerMeter,
                               (ba.posM.y + bb.posM.y) * 0.5f * kPixelsPerMeter, 0.0f};
                ev.normal = {normal.x, normal.y, 0.0f};
                outEvents.push_back(ev);
            }
        }
    }

    for (std::uint64_t pk : m_impl->prevCollisions) {
        if (!curCollisions.contains(pk)) {
            if (auto it = m_impl->pairLookup.find(pk); it != m_impl->pairLookup.end()) {
                ContactEvent ev;
                ev.type = ContactEventType::CollisionExit;
                ev.is2D = true;
                ev.node2DA = it->second.first;
                ev.node2DB = it->second.second;
                outEvents.push_back(ev);
            }
        }
    }
    for (std::uint64_t pk : m_impl->prevTriggers) {
        if (!curTriggers.contains(pk)) {
            if (auto it = m_impl->pairLookup.find(pk); it != m_impl->pairLookup.end()) {
                ContactEvent ev;
                ev.type = ContactEventType::TriggerExit;
                ev.is2D = true;
                ev.node2DA = it->second.first;
                ev.node2DB = it->second.second;
                outEvents.push_back(ev);
            }
        }
    }

    m_impl->prevCollisions = std::move(curCollisions);
    m_impl->prevTriggers = std::move(curTriggers);
    m_lastBroadphasePairs = broadPairs;
    m_lastContactCount = contactPts;
#endif
}

RaycastHit2D Physics2DWorld::raycastPx(const core::Vec2& originPx, const core::Vec2& dir, float maxDistancePx) const {
    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
    if (len < 1e-6f || maxDistancePx <= 0.0f) return {};
    const core::Vec2 nd{dir.x / len, dir.y / len};

    RaycastHit2D best;
    best.distancePx = maxDistancePx;

    for (const auto& st : allBodyStates()) {
        const float minX = st.positionPx.x - st.shape.halfExtents2D.x;
        const float maxX = st.positionPx.x + st.shape.halfExtents2D.x;
        const float minY = st.positionPx.y - st.shape.halfExtents2D.y;
        const float maxY = st.positionPx.y + st.shape.halfExtents2D.y;

        float tmin = 0.0f;
        float tmax = best.distancePx;
        int hitAxis = -1;
        float hitSign = -1.0f;

        for (int a = 0; a < 2; ++a) {
            const float o = (a == 0) ? originPx.x : originPx.y;
            const float d = (a == 0) ? nd.x : nd.y;
            const float mn = (a == 0) ? minX : minY;
            const float mx = (a == 0) ? maxX : maxY;
            if (std::abs(d) < 1e-6f) {
                if (o < mn || o > mx) { tmin = tmax + 1.0f; break; }
            } else {
                const float invD = 1.0f / d;
                float t1 = (mn - o) * invD;
                float t2 = (mx - o) * invD;
                float s = -1.0f;
                if (t1 > t2) { std::swap(t1, t2); s = 1.0f; }
                if (t1 > tmin) { tmin = t1; hitAxis = a; hitSign = s; }
                tmax = std::min(tmax, t2);
                if (tmin > tmax) break;
            }
        }
        if (tmin <= tmax && tmin < best.distancePx && hitAxis >= 0) {
            best.hit = true;
            best.nodeId = st.nodeId;
            best.distancePx = tmin;
            best.pointPx = originPx + nd * tmin;
            best.normal = {hitAxis == 0 ? hitSign : 0.0f, hitAxis == 1 ? hitSign : 0.0f};
        }
    }

    const core::Vec2 rayEnd = best.hit ? best.pointPx : (originPx + nd * maxDistancePx);
    m_debugRays.push_back({originPx, rayEnd, DebugLineColor::TriggerRed});
    if (m_debugRays.size() > 64) m_debugRays.erase(m_debugRays.begin());
    return best;
}

std::vector<DebugLine2D> Physics2DWorld::collectDebugLines() const {
    std::vector<DebugLine2D> lines;
    for (const auto& st : allBodyStates()) {
        DebugLineColor col = DebugLineColor::ActiveOrange;
        if (st.shape.isTrigger) col = DebugLineColor::TriggerRed;
        else if (st.motionType == MotionType::Static) col = DebugLineColor::StaticGreen;
        else if (st.sleeping) col = DebugLineColor::SleepingBlue;

        const core::Vec2 p = st.positionPx;
        const core::Vec2 h = st.shape.halfExtents2D;
        const core::Vec2 p0{p.x - h.x, p.y - h.y};
        const core::Vec2 p1{p.x + h.x, p.y - h.y};
        const core::Vec2 p2{p.x + h.x, p.y + h.y};
        const core::Vec2 p3{p.x - h.x, p.y + h.y};
        lines.push_back({p0, p1, col});
        lines.push_back({p1, p2, col});
        lines.push_back({p2, p3, col});
        lines.push_back({p3, p0, col});
    }
    lines.insert(lines.end(), m_debugRays.begin(), m_debugRays.end());
    return lines;
}

std::size_t Physics2DWorld::activeBodyCount() const {
    std::size_t active = 0;
    for (const auto& st : allBodyStates()) {
        if (st.motionType != MotionType::Static && !st.sleeping) ++active;
    }
    return active;
}

} // namespace irrcry::physics
