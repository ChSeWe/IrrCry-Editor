#include "engine/IrrlichtPhysicsBridge.h"
#include "core/CVarSystem.h"
#include "engine/Scene2DService.h"
#include "engine/TerrainService.h"
#include "physics/TransformHierarchy.h"

#include <irrlicht.h>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace irrcry::engine {

namespace {
constexpr core::EntityId kGroundPlaneEntityId{900001ULL};
constexpr core::Node2DId kTileBaseSyntheticId{950000ULL};

physics::Quat nlerpQuat(const physics::Quat& a, const physics::Quat& b, float t) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    physics::Quat target = b;
    if (dot < 0.0f) {
        target = {-b.x, -b.y, -b.z, -b.w};
    }
    physics::Quat r{
        a.x + (target.x - a.x) * t,
        a.y + (target.y - a.y) * t,
        a.z + (target.z - a.z) * t,
        a.w + (target.w - a.w) * t
    };
    const float len = std::max(1e-5f, std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w));
    return {r.x / len, r.y / len, r.z / len, r.w / len};
}
} // namespace

IrrlichtPhysicsBridge::IrrlichtPhysicsBridge() {
    m_module.attachWorlds(&m_world3D, &m_world2D);
}

void IrrlichtPhysicsBridge::rebuildAndCaptureInitialState(
    const core::ISceneBridge& sceneBridge,
    const core::ComponentRegistry& components,
    const Scene2DService& scene2D,
    const TerrainService* terrain
) {
    m_module.clearAll();
    m_initialTransforms3D.clear();
    m_initialTransforms2D.clear();

    const float g3d = core::CVarSystem::instance().getFloat("p_gravity", -9.81f);
    const float g2d = core::CVarSystem::instance().getFloat("p_2dGravity", 980.0f);
    m_world3D.setGravity({0.0f, g3d, 0.0f});
    m_world2D.setGravityPx({0.0f, g2d});

    // Static ground slab at Y = terrainHeight - 0.5 (top face = 0.0f)
    {
        const float baseH = (terrain != nullptr && terrain->isVisible()) ? terrain->heightAt(0.0f, 0.0f) : 0.0f;
        physics::Body3DDesc ground;
        ground.entityId = kGroundPlaneEntityId;
        ground.motionType = physics::MotionType::Static;
        ground.shape.type = physics::ShapeType::Box;
        ground.shape.halfExtents = {150.0f, 0.5f, 150.0f};
        ground.position = {0.0f, baseH - 0.5f, 0.0f};
        ground.friction = 0.7f;
        ground.restitution = 0.1f;
        m_world3D.createOrUpdateBody(ground);
    }

    // Register 3D RigidBodies
    for (core::EntityId eid : components.entitiesWithComponent(core::ComponentKind::RigidBody)) {
        const auto* rb = components.findComponent<core::RigidBodyComponent>(eid);
        const auto posOpt = sceneBridge.getEntityPosition(eid);
        if (rb == nullptr || !rb->enabled || !posOpt) continue;

        core::Transform initialTf;
        initialTf.position = *posOpt;
        if (auto rotOpt = sceneBridge.getEntityRotation(eid)) {
            initialTf.rotationEulerDeg = *rotOpt;
        }
        m_initialTransforms3D[eid] = initialTf;

        physics::Body3DDesc bd;
        bd.entityId = eid;
        if (rb->isStatic || rb->motionType == 0) {
            bd.motionType = physics::MotionType::Static;
        } else if (rb->motionType == 1) {
            bd.motionType = physics::MotionType::Kinematic;
        } else {
            bd.motionType = physics::MotionType::Dynamic;
        }
        bd.shape.type = static_cast<physics::ShapeType>(std::clamp(rb->shapeType, 0, 2));
        bd.shape.halfExtents = rb->halfExtents;
        bd.shape.radius = rb->radius;
        bd.shape.halfHeight = rb->halfHeight;
        bool hierarchyCycle = false;
        const auto worldTf = physics::hierarchy::toWorld(sceneBridge, eid, &hierarchyCycle);
        if (hierarchyCycle) continue;
        bd.position = worldTf.position;
        bd.rotationEulerDeg = physics::quatToEulerDeg(worldTf.rotation);
        physics::hierarchy::scaleShape(bd.shape, worldTf.scale);
        bd.mass = rb->mass;
        bd.friction = rb->friction;
        bd.restitution = rb->restitution;
        bd.linearDamping = rb->linearDamping;
        bd.gravityScale = rb->useGravity ? rb->gravityScale : 0.0f;
        bd.ccdEnabled = rb->ccdEnabled;
        bd.velocity = rb->velocity;
        m_world3D.createOrUpdateBody(bd);
    }

    // Register 3D TriggerVolumes
    for (core::EntityId eid : components.entitiesWithComponent(core::ComponentKind::TriggerVolume)) {
        const auto* tv = components.findComponent<core::TriggerVolumeComponent>(eid);
        const auto posOpt = sceneBridge.getEntityPosition(eid);
        if (tv == nullptr || !tv->enabled || !posOpt) continue;

        physics::Body3DDesc bd;
        bd.entityId = eid;
        bd.motionType = physics::MotionType::Kinematic;
        bd.shape.type = physics::ShapeType::Box;
        bd.shape.halfExtents = tv->halfExtents;
        bd.shape.isTrigger = true;
        bool hierarchyCycle = false;
        const auto worldTf = physics::hierarchy::toWorld(sceneBridge, eid, &hierarchyCycle);
        if (hierarchyCycle) continue;
        bd.position = worldTf.position;
        bd.rotationEulerDeg = physics::quatToEulerDeg(worldTf.rotation);
        physics::hierarchy::scaleShape(bd.shape, worldTf.scale);
        m_world3D.createOrUpdateBody(bd);
    }

    // Register 2D TileMap solid & One-Way tiles into Box2D world
    const auto& tm = scene2D.tileMap();
    const float ts = static_cast<float>(tm.tileSizePx());
    std::uint64_t tileSyn = 0;
    for (int cy = 0; cy < tm.rows(); ++cy) {
        for (int cx = 0; cx < tm.cols(); ++cx) {
            const auto cell = tm.getTile(cx, cy);
            if (!cell.physicsSolid) continue;
            physics::Body2DDesc td;
            td.nodeId = core::Node2DId{kTileBaseSyntheticId.value + tileSyn++};
            td.motionType = physics::MotionType::Static;
            td.shape.type = physics::ShapeType::Box;
            td.shape.halfExtents2D = {ts * 0.5f, ts * 0.5f};
            td.shape.oneWay2D = cell.oneWayPlatform;
            td.positionPx = {(static_cast<float>(cx) + 0.5f) * ts, (static_cast<float>(cy) + 0.5f) * ts};
            m_world2D.createOrUpdateBody(td);
        }
    }

    // Register 2D CharacterBody2D & Area2D nodes
    for (const auto& n : scene2D.allNodes()) {
        if (n.kind != Node2DKind::CharacterBody2D && n.kind != Node2DKind::Area2D) continue;
        m_initialTransforms2D[n.id] = n.transform;

        physics::Body2DDesc bd;
        bd.nodeId = n.id;
        bd.motionType = (n.kind == Node2DKind::Area2D) ? physics::MotionType::Static : physics::MotionType::Dynamic;
        bd.shape.type = physics::ShapeType::Box;
        bd.shape.halfExtents2D = {n.sizePx.x * 0.5f, n.sizePx.y * 0.5f};
        bd.shape.isTrigger = (n.kind == Node2DKind::Area2D);
        bd.positionPx = n.transform.positionPx;
        bd.rotationDeg = n.transform.rotationDeg;
        bd.gravityScale = n.gravityScale;
        bd.velocityPx = n.velocityPx;
        m_world2D.createOrUpdateBody(bd);
    }

    m_activeSession = true;
}

void IrrlichtPhysicsBridge::step(
    float deltaSec,
    core::ISceneBridge& sceneBridge,
    core::ComponentRegistry& components,
    Scene2DService& scene2D,
    const TerrainService* terrain
) {
    if (!m_activeSession) {
        rebuildAndCaptureInitialState(sceneBridge, components, scene2D, terrain);
    }

    // 1. Push Kinematic bodies before fixed-step integration
    auto pushKinematics = [&](float /*fixedDt*/) {
        for (core::EntityId eid : components.entitiesWithComponent(core::ComponentKind::RigidBody)) {
            const auto* rb = components.findComponent<core::RigidBodyComponent>(eid);
            if (rb == nullptr || !rb->enabled || rb->motionType != 1) continue;
            bool hierarchyCycle = false;
            const auto worldTf = physics::hierarchy::toWorld(sceneBridge, eid, &hierarchyCycle);
            if (!hierarchyCycle) m_world3D.setKinematicTarget(eid, worldTf.position, physics::quatToEulerDeg(worldTf.rotation));
        }
        for (core::EntityId eid : components.entitiesWithComponent(core::ComponentKind::TriggerVolume)) {
            bool hierarchyCycle = false;
            const auto worldTf = physics::hierarchy::toWorld(sceneBridge, eid, &hierarchyCycle);
            if (!hierarchyCycle) m_world3D.setKinematicTarget(eid, worldTf.position, physics::quatToEulerDeg(worldTf.rotation));
        }
    };

    const int substeps = m_module.step(deltaSec, pushKinematics);
    const float alpha = m_module.interpolationAlpha();

    // 2. Sync world-space physics transforms back into parent-local scene TRS.
    // Parents are processed first so dynamic children use the parent's latest pose.
    auto bodyStates = m_world3D.allBodyStates();
    const auto hierarchyDepth = [&](core::EntityId id) {
        std::size_t depth = 0;
        std::unordered_set<std::uint64_t> seen;
        auto current = id;
        while (current.isValid() && seen.insert(current.value).second) {
            auto parent = sceneBridge.getEntityParent(current);
            if (!parent) break;
            ++depth;
            current = *parent;
        }
        return depth;
    };
    std::stable_sort(bodyStates.begin(), bodyStates.end(), [&](const auto& a, const auto& b) {
        return hierarchyDepth(a.entityId) < hierarchyDepth(b.entityId);
    });
    for (const auto& st : bodyStates) {
        if (st.entityId == kGroundPlaneEntityId || st.motionType != physics::MotionType::Dynamic) continue;
        const core::Vec3 interpPos = st.prevPosition + (st.position - st.prevPosition) * alpha;
        const physics::Quat interpRot = nlerpQuat(st.prevRotation, st.rotation, alpha);
        bool hierarchyCycle = false;
        const auto currentWorld = physics::hierarchy::toWorld(sceneBridge, st.entityId, &hierarchyCycle);
        if (hierarchyCycle) continue;
        physics::hierarchy::TRS worldTf{interpPos, interpRot, currentWorld.scale};
        const auto parentId = sceneBridge.getEntityParent(st.entityId);
        if (parentId) {
            bool parentCycle = false;
            const auto parentWorld = physics::hierarchy::toWorld(sceneBridge, *parentId, &parentCycle);
            if (parentCycle) continue;
            const auto localTf = physics::hierarchy::tryToLocal(parentWorld, worldTf);
            if (!localTf) continue; // Singular parent scale cannot represent a child-local pose.
            sceneBridge.setEntityPosition(st.entityId, localTf->position);
            sceneBridge.setEntityRotation(st.entityId, physics::quatToEulerDeg(localTf->rotation));
        } else {
            sceneBridge.setEntityPosition(st.entityId, interpPos);
            sceneBridge.setEntityRotation(st.entityId, physics::quatToEulerDeg(interpRot));
        }
        if (auto* rb = components.findComponent<core::RigidBodyComponent>(st.entityId)) {
            rb->velocity = st.linearVelocity;
            rb->grounded = st.grounded;
        }
    }

    // 3. Sync 2D dynamic bodies if any stepped
    if (substeps > 0) {
        for (const auto& st2d : m_world2D.allBodyStates()) {
            if (st2d.motionType != physics::MotionType::Dynamic || st2d.nodeId.value >= kTileBaseSyntheticId.value) {
                continue;
            }
            const core::Vec2 interpPx = st2d.prevPositionPx + (st2d.positionPx - st2d.prevPositionPx) * alpha;
            if (auto* node = scene2D.findNode2DMutable(st2d.nodeId)) {
                node->transform.positionPx = interpPx;
                node->velocityPx = st2d.linearVelocityPx;
                node->onFloor = st2d.grounded;
            }
        }
    }

    // 4. Drain thread-safe physics events & forward to GraphEvaluator / callbacks
    const auto events = m_module.drainEvents();
    for (const auto& ev : events) {
        if (m_eventCallback) {
            m_eventCallback(ev);
        }
    }
}

void IrrlichtPhysicsBridge::stopAndRestoreInitialState(
    core::ISceneBridge& sceneBridge,
    core::ComponentRegistry& components,
    Scene2DService& scene2D
) {
    for (const auto& [eid, tf] : m_initialTransforms3D) {
        sceneBridge.setEntityPosition(eid, tf.position);
        sceneBridge.setEntityRotation(eid, tf.rotationEulerDeg);
        if (auto* rb = components.findComponent<core::RigidBodyComponent>(eid)) {
            rb->velocity = {};
            rb->grounded = false;
        }
    }
    for (const auto& [nid, tf2d] : m_initialTransforms2D) {
        if (auto* n = scene2D.findNode2DMutable(nid)) {
            n->transform = tf2d;
            n->velocityPx = {};
            n->onFloor = false;
        }
    }
    m_module.clearAll();
    m_initialTransforms3D.clear();
    m_initialTransforms2D.clear();
    m_activeSession = false;
}

void IrrlichtPhysicsBridge::renderDebugOverlay3D(irr::video::IVideoDriver* driver) const {
    if (driver == nullptr) return;
    if (!core::CVarSystem::instance().getBool("r_physicsDebugDraw", false)) return;

    irr::video::SMaterial mat;
    mat.Lighting = false;
    mat.ZWriteEnable = false;
    mat.Thickness = 1.5f;
    driver->setMaterial(mat);
    driver->setTransform(irr::video::ETS_WORLD, irr::core::IdentityMatrix);

    for (const auto& line : m_world3D.collectDebugLines()) {
        irr::video::SColor col(255, 245, 150, 45);
        switch (line.color) {
            case physics::DebugLineColor::StaticGreen:  col = irr::video::SColor(255, 70, 215, 110); break;
            case physics::DebugLineColor::SleepingBlue: col = irr::video::SColor(255, 80, 165, 255); break;
            case physics::DebugLineColor::ActiveOrange: col = irr::video::SColor(255, 245, 150, 45); break;
            case physics::DebugLineColor::TriggerRed:   col = irr::video::SColor(255, 240, 68, 68); break;
        }
        driver->draw3DLine(
            {line.start.x, line.start.y, line.start.z},
            {line.end.x, line.end.y, line.end.z},
            col
        );
    }
}

} // namespace irrcry::engine
