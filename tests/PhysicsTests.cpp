#include "core/CVarSystem.h"
#include "core/SceneBridge.h"
#include "graph/GraphEvaluator.h"
#include "graph/GraphModel.h"
#include "graph/NodeRegistry.h"
#include "physics/Physics2DWorld.h"
#include "physics/Physics3DWorld.h"
#include "physics/PhysicsModule.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <unordered_map>

using namespace irrcry;

namespace {

class TestPhysicsSceneBridge final : public core::ISceneBridge {
public:
    physics::Physics3DWorld* w3d{nullptr};
    physics::Physics2DWorld* w2d{nullptr};
    std::unordered_map<core::EntityId, core::Vec3> positions3D;
    std::unordered_map<core::EntityId, core::Vec3> rotations3D;
    std::unordered_map<core::Node2DId, core::Vec2> positions2D;

    [[nodiscard]] std::optional<core::Vec3> getEntityPosition(core::EntityId id) const override {
        if (auto it = positions3D.find(id); it != positions3D.end()) return it->second;
        return std::nullopt;
    }
    bool setEntityPosition(core::EntityId id, const core::Vec3& pos) override {
        positions3D[id] = pos;
        return true;
    }
    [[nodiscard]] std::optional<core::Vec3> getEntityRotation(core::EntityId id) const override {
        if (auto it = rotations3D.find(id); it != rotations3D.end()) return it->second;
        return std::nullopt;
    }
    bool setEntityRotation(core::EntityId id, const core::Vec3& rotDeg) override {
        rotations3D[id] = rotDeg;
        return true;
    }
    [[nodiscard]] std::optional<bool> isEntityVisible(core::EntityId) const override { return true; }
    bool setEntityVisible(core::EntityId, bool) override { return true; }

    bool applyPhysicsImpulse(core::EntityId id, const core::Vec3& impulse) override {
        return w3d ? w3d->addImpulse(id, impulse) : false;
    }
    bool addPhysicsForce3D(core::EntityId id, const core::Vec3& force) override {
        return w3d ? w3d->addForce(id, force) : false;
    }
    bool setPhysicsLinearVelocity3D(core::EntityId id, const core::Vec3& velocity) override {
        return w3d ? w3d->setLinearVelocity(id, velocity) : false;
    }
    [[nodiscard]] RaycastResult3D raycastPhysics3D(const core::Vec3& origin, const core::Vec3& dir, float maxDist) override {
        RaycastResult3D r;
        if (!w3d) return r;
        const auto hit = w3d->raycast(origin, dir, maxDist);
        r.hit = hit.hit;
        r.entityId = hit.entityId;
        r.distance = hit.distance;
        r.point = hit.point;
        r.normal = hit.normal;
        return r;
    }
    bool applyPhysicsImpulse2D(core::Node2DId id, const core::Vec2& impulsePx) override {
        return w2d ? w2d->applyLinearImpulse(id, impulsePx) : false;
    }
    bool setPhysicsVelocity2D(core::Node2DId id, const core::Vec2& velPx) override {
        return w2d ? w2d->setVelocity(id, velPx) : false;
    }
    [[nodiscard]] std::optional<core::Vec3> getPhysicsVelocity3D(core::EntityId id) const override {
        if (!w3d) return std::nullopt;
        if (auto st = w3d->getBodyState(id)) return st->linearVelocity;
        return std::nullopt;
    }
    [[nodiscard]] std::optional<core::Vec2> getPhysicsVelocity2D(core::Node2DId id) const override {
        if (!w2d) return std::nullopt;
        if (auto st = w2d->getBodyState(id)) return st->linearVelocityPx;
        return std::nullopt;
    }
    [[nodiscard]] bool isPhysicsGrounded3D(core::EntityId id) const override {
        if (!w3d) return false;
        if (auto st = w3d->getBodyState(id)) return st->grounded;
        return false;
    }
    [[nodiscard]] bool isPhysicsGrounded2D(core::Node2DId id) const override {
        if (!w2d) return false;
        if (auto st = w2d->getBodyState(id)) return st->grounded;
        return false;
    }
};

void testFixedTimestepAndMetrics() {
    physics::Physics3DWorld w3d;
    physics::Physics2DWorld w2d;
    physics::PhysicsModule mod;
    mod.attachWorlds(&w3d, &w2d);

    // Sub-frame delta accumulates cleanly without stepping
    assert(mod.step(0.005f) == 0);
    assert(mod.interpolationAlpha() > 0.25f && mod.interpolationAlpha() < 0.35f);

    // Large frame delta (0.5s) clamps to kMaxFrameDt (0.1s) and caps substeps to kMaxSubsteps (4)
    const int steps = mod.step(0.5f);
    assert(steps == physics::kMaxSubsteps);
    assert(mod.interpolationAlpha() >= 0.0f && mod.interpolationAlpha() < 1.0f);

    const auto m = mod.collectMetrics();
    assert(m.p50StepMs <= m.p95StepMs && m.p95StepMs <= m.p99StepMs);
    assert(!m.backend3D.empty() && !m.backend2D.empty());
}

void testPhysics3DDropBounceSleepRaycastAndEvents() {
    physics::Physics3DWorld w3d;
    physics::Physics2DWorld w2d;
    physics::PhysicsModule mod;
    mod.attachWorlds(&w3d, &w2d);

    physics::Body3DDesc floor;
    floor.entityId = core::EntityId{1};
    floor.motionType = physics::MotionType::Static;
    floor.shape.type = physics::ShapeType::Box;
    floor.shape.halfExtents = {20.0f, 0.5f, 20.0f};
    floor.position = {0.0f, -0.5f, 0.0f};
    assert(w3d.createOrUpdateBody(floor).isValid());

    physics::Body3DDesc box;
    box.entityId = core::EntityId{2};
    box.motionType = physics::MotionType::Dynamic;
    box.shape.type = physics::ShapeType::Box;
    box.shape.halfExtents = {0.5f, 0.5f, 0.5f};
    box.position = {0.0f, 4.0f, 0.0f};
    box.mass = 2.0f;
    box.restitution = 0.25f;
    box.friction = 0.6f;
    assert(w3d.createOrUpdateBody(box).isValid());

    // Trigger placed mid-air at Y=2.5 (halfY=0.5 -> [2.0, 3.0]): box enters while falling and exits above floor Y=0.5
    physics::Body3DDesc trig;
    trig.entityId = core::EntityId{3};
    trig.motionType = physics::MotionType::Kinematic;
    trig.shape.type = physics::ShapeType::Box;
    trig.shape.halfExtents = {1.5f, 0.5f, 1.5f};
    trig.shape.isTrigger = true;
    trig.position = {0.0f, 2.5f, 0.0f};
    assert(w3d.createOrUpdateBody(trig).isValid());

    bool sawCollisionEnter = false;
    bool sawTriggerEnter = false;
    bool sawTriggerExit = false;

    for (int i = 0; i < 240; ++i) {
        mod.step(1.0f / 60.0f);
        for (const auto& ev : mod.drainEvents()) {
            if (ev.type == physics::ContactEventType::CollisionEnter &&
                ((ev.entityA == core::EntityId{1} && ev.entityB == core::EntityId{2}) ||
                 (ev.entityA == core::EntityId{2} && ev.entityB == core::EntityId{1}))) {
                sawCollisionEnter = true;
            }
            if (ev.type == physics::ContactEventType::TriggerEnter &&
                (ev.entityA == core::EntityId{3} || ev.entityB == core::EntityId{3})) {
                sawTriggerEnter = true;
            }
            if (ev.type == physics::ContactEventType::TriggerExit &&
                (ev.entityA == core::EntityId{3} || ev.entityB == core::EntityId{3})) {
                sawTriggerExit = true;
            }
        }
    }

    assert(sawCollisionEnter);
    assert(sawTriggerEnter);
    assert(sawTriggerExit);

    auto st = w3d.getBodyState(core::EntityId{2});
    assert(st.has_value());
    assert(st->grounded);
    assert(std::abs(st->position.y - 0.5f) < 0.08f);
    assert(st->sleeping);

    // Raycast straight down hits dynamic box at Y = 1.0 (note trigger ignored or below; let's check hit.entityId == 2 or 3? Wait: trigger is skipped or hit?)
    // Let's move trigger aside first to test raycast directly on dynamic box #2
    assert(w3d.setKinematicTarget(core::EntityId{3}, {10.0f, 2.5f, 0.0f}, {}));
    mod.step(1.0f / 60.0f);
    const auto hit = w3d.raycast({0.0f, 10.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 30.0f);
    assert(hit.hit);
    assert(hit.entityId == core::EntityId{2});
    assert(std::abs(hit.point.y - 1.0f) < 0.08f);

    // Wireframe Debug-Draw colors
    const auto lines = w3d.collectDebugLines();
    assert(!lines.empty());
    bool hasGreen = false, hasBlue = false, hasRed = false;
    for (const auto& l : lines) {
        if (l.color == physics::DebugLineColor::StaticGreen) hasGreen = true;
        if (l.color == physics::DebugLineColor::SleepingBlue) hasBlue = true;
        if (l.color == physics::DebugLineColor::TriggerRed) hasRed = true;
    }
    assert(hasGreen && hasBlue && hasRed);

    // Jump impulse lifts box off ground & triggers CollisionExit
    assert(w3d.addImpulse(core::EntityId{2}, {0.0f, 12.0f, 0.0f}));
    bool sawExit = false;
    for (int i = 0; i < 30; ++i) {
        mod.step(1.0f / 60.0f);
        for (const auto& ev : mod.drainEvents()) {
            if (ev.type == physics::ContactEventType::CollisionExit) {
                sawExit = true;
            }
        }
    }
    assert(sawExit);

    // Quat <-> Euler roundtrip
    const physics::Quat q = physics::eulerDegToQuat({15.0f, -35.0f, 10.0f});
    const core::Vec3 e = physics::quatToEulerDeg(q);
    assert(std::abs(e.x - 15.0f) < 0.5f && std::abs(e.y + 35.0f) < 0.5f && std::abs(e.z - 10.0f) < 0.5f);
}

void testPhysics2DPixelScalingAndOneWay() {
    physics::Physics3DWorld w3d;
    physics::Physics2DWorld w2d;
    physics::PhysicsModule mod;
    mod.attachWorlds(&w3d, &w2d);

    // Static platform (top at y = 300px)
    physics::Body2DDesc plat;
    plat.nodeId = core::Node2DId{10};
    plat.motionType = physics::MotionType::Static;
    plat.shape.halfExtents2D = {128.0f, 16.0f};
    plat.shape.oneWay2D = true;
    plat.positionPx = {200.0f, 316.0f}; // top = 300px
    assert(w2d.createOrUpdateBody(plat).isValid());

    // Character rising up from below (y = 360px, vy = -450 px/s) passes through one-way platform
    physics::Body2DDesc player;
    player.nodeId = core::Node2DId{11};
    player.motionType = physics::MotionType::Dynamic;
    player.shape.halfExtents2D = {16.0f, 16.0f};
    player.positionPx = {200.0f, 360.0f};
    player.velocityPx = {0.0f, -450.0f};
    assert(w2d.createOrUpdateBody(player).isValid());

    for (int i = 0; i < 45; ++i) {
        mod.step(1.0f / 60.0f);
    }
    auto stUp = w2d.getBodyState(core::Node2DId{11});
    assert(stUp.has_value());
    assert(stUp->positionPx.y < 300.0f); // passed above platform

    // Let it fall back onto the one-way platform
    bool landed2D = false;
    for (int i = 0; i < 120; ++i) {
        mod.step(1.0f / 60.0f);
        auto st = w2d.getBodyState(core::Node2DId{11});
        if (st && st->grounded) {
            landed2D = true;
            assert(std::abs(st->positionPx.y - 284.0f) < 6.0f); // 300 - 16 halfH = 284
            break;
        }
    }
    assert(landed2D);

    const auto lines2d = w2d.collectDebugLines();
    assert(!lines2d.empty());
}

void testFlowGraphPhysicsNodes() {
    physics::Physics3DWorld w3d;
    physics::Physics2DWorld w2d;
    physics::PhysicsModule mod;
    mod.attachWorlds(&w3d, &w2d);

    physics::Body3DDesc floor;
    floor.entityId = core::EntityId{100};
    floor.motionType = physics::MotionType::Static;
    floor.shape.halfExtents = {10.0f, 0.5f, 10.0f};
    floor.position = {0.0f, -0.5f, 0.0f};
    w3d.createOrUpdateBody(floor);

    physics::Body3DDesc actor;
    actor.entityId = core::EntityId{101};
    actor.motionType = physics::MotionType::Dynamic;
    actor.shape.halfExtents = {0.5f, 0.5f, 0.5f};
    actor.position = {0.0f, 0.5f, 0.0f};
    w3d.createOrUpdateBody(actor);
    mod.step(1.0f / 60.0f); // generate contact & grounded state

    TestPhysicsSceneBridge bridge;
    bridge.w3d = &w3d;
    bridge.w2d = &w2d;

    auto& reg = graph::NodeRegistry::instance();
    graph::Graph g;
    const core::NodeId onColId = reg.createNodeInstance(g, "Physics:OnCollisionEnter", 0.0f, 0.0f);
    const core::NodeId rayId = reg.createNodeInstance(g, "Physics3D:Raycast", 250.0f, 0.0f);
    const core::NodeId impulseId = reg.createNodeInstance(g, "Physics3D:AddImpulse", 500.0f, 0.0f);
    const core::NodeId isGndId = reg.createNodeInstance(g, "Physics:IsGrounded", 250.0f, 200.0f);
    const core::NodeId condId = reg.createNodeInstance(g, "Logic:Branch", 700.0f, 0.0f);
    const core::NodeId printId = reg.createNodeInstance(g, "Debug:Print", 950.0f, 0.0f);

    const auto* onCol = g.findNode(onColId);
    const auto* ray = g.findNode(rayId);
    const auto* imp = g.findNode(impulseId);
    const auto* gnd = g.findNode(isGndId);
    const auto* cond = g.findNode(condId);
    const auto* prt = g.findNode(printId);

    g.findPort(gnd->findInput("Entity")->id)->defaultValue = graph::PortValue::makeEntityId(core::EntityId{101});
    g.findPort(imp->findInput("Entity")->id)->defaultValue = graph::PortValue::makeEntityId(core::EntityId{101});
    g.findPort(imp->findInput("Impulse")->id)->defaultValue = graph::PortValue::makeVec3({0.0f, 10.0f, 0.0f});
    g.findPort(prt->findInput("Message")->id)->defaultValue = graph::PortValue::makeString("HIT_GROUNDED_OK");

    g.addLink(onCol->findOutput("Out")->id, ray->findInput("In")->id);
    g.addLink(ray->findOutput("Out")->id, imp->findInput("In")->id);
    g.addLink(imp->findOutput("Out")->id, cond->findInput("In")->id);
    g.addLink(gnd->findOutput("Grounded3D")->id, cond->findInput("Condition")->id);
    g.addLink(cond->findOutput("True")->id, prt->findInput("In")->id);

    graph::GraphEvaluator eval(&bridge);
    eval.reset(&g);
    eval.triggerPhysicsEvent(
        g,
        graph::GraphEvaluator::PhysicsGraphEventKind::CollisionEnter,
        core::EntityId{100},
        core::EntityId{101},
        {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}
    );

    assert(eval.recentActiveNodes(&g).contains(printId));
    const auto stAfter = w3d.getBodyState(core::EntityId{101});
    assert(stAfter && stAfter->linearVelocity.y > 0.5f);
}

} // namespace

int main() {
    testFixedTimestepAndMetrics();
    testPhysics3DDropBounceSleepRaycastAndEvents();
    testPhysics2DPixelScalingAndOneWay();
    testFlowGraphPhysicsNodes();
    std::cout << "ALL IRRCRY PHYSICS CORE + 3D + 2D + FLOWGRAPH TESTS PASSED!\n";
    return 0;
}
