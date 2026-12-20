#include "graph/NodeRegistry.h"

namespace irrcry::graph {

namespace {

core::EntityId resolvePhysicsEntity(NodeExecutionContext& ctx) {
    const core::EntityId portId = ctx.getInput("Entity").asEntityId();
    return portId.isValid() ? portId : ctx.node.targetEntityId;
}

core::Node2DId resolvePhysicsNode2D(NodeExecutionContext& ctx) {
    const auto raw = ctx.getInput("Node2DId").asInt();
    if (raw > 0) {
        return core::Node2DId{static_cast<std::uint64_t>(raw)};
    }
    return core::Node2DId{ctx.node.targetEntityId.value};
}

} // namespace

void registerPhysicsNodes(NodeRegistry& registry) {
    // --- Physics Events (Jolt 3D + Box2D 2D) ---
    registry.registerNode({
        "Physics:OnCollisionEnter", "On Collision Enter", "Physics",
        "Fires when two physics bodies begin colliding.", true, false,
        {PortSpec::entityId("EntityFilter", {})},
        {
            PortSpec::exec("Out"),
            PortSpec::entityId("EntityA", {}),
            PortSpec::entityId("EntityB", {}),
            PortSpec::vec3("HitPoint", {}),
            PortSpec::vec3("Normal", {0.0f, 1.0f, 0.0f})
        },
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics:OnCollisionExit", "On Collision Exit", "Physics",
        "Fires when two physics bodies stop colliding.", true, false,
        {PortSpec::entityId("EntityFilter", {})},
        {
            PortSpec::exec("Out"),
            PortSpec::entityId("EntityA", {}),
            PortSpec::entityId("EntityB", {})
        },
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics:OnTriggerEnter", "On Trigger Enter", "Physics",
        "Fires when a physics body enters a TriggerVolume or Area2D.", true, false,
        {PortSpec::entityId("TriggerEntity", {})},
        {
            PortSpec::exec("Out"),
            PortSpec::entityId("TriggerEntity", {}),
            PortSpec::entityId("OtherEntity", {})
        },
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics:OnTriggerExit", "On Trigger Exit", "Physics",
        "Fires when a body leaves a TriggerVolume or Area2D.", true, false,
        {PortSpec::entityId("TriggerEntity", {})},
        {PortSpec::exec("Out"), PortSpec::entityId("TriggerEntity", {}), PortSpec::entityId("OtherEntity", {})},
        [](NodeExecutionContext& ctx) { ctx.triggerExec("Out"); }
    });

    // --- Physics3D Actions ---
    registry.registerNode({
        "Physics3D:AddForce", "3D Add Force", "Physics",
        "Applies a continuous force vector (N) to a 3D dynamic RigidBody.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Force", {0.0f, 20.0f, 0.0f})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolvePhysicsEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->addPhysicsForce3D(id, ctx.getInput("Force").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics3D:AddImpulse", "3D Add Impulse", "Physics",
        "Applies an instantaneous impulse vector (N*s) to a 3D dynamic RigidBody.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Impulse", {0.0f, 6.0f, 0.0f})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolvePhysicsEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->applyPhysicsImpulse(id, ctx.getInput("Impulse").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics3D:SetLinearVelocity", "3D Set Linear Velocity", "Physics",
        "Sets linear velocity (m/s) directly on a 3D RigidBody.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Velocity", {0.0f, 0.0f, 0.0f})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolvePhysicsEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->setPhysicsLinearVelocity3D(id, ctx.getInput("Velocity").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics3D:Raycast", "3D Raycast", "Physics",
        "Casts a ray in the 3D physics world and returns the closest hit.", false, false,
        {
            PortSpec::exec("In"),
            PortSpec::vec3("Origin", {0.0f, 5.0f, 0.0f}),
            PortSpec::vec3("Direction", {0.0f, -1.0f, 0.0f}),
            PortSpec::floating("MaxDistance", 100.0f)
        },
        {
            PortSpec::exec("Out"),
            PortSpec::boolean("Hit", false),
            PortSpec::entityId("Entity", {}),
            PortSpec::vec3("HitPoint", {}),
            PortSpec::vec3("Normal", {0.0f, 1.0f, 0.0f}),
            PortSpec::floating("Distance", 0.0f)
        },
        [](NodeExecutionContext& ctx) {
            core::ISceneBridge::RaycastResult3D hit;
            if (ctx.sceneBridge != nullptr) {
                hit = ctx.sceneBridge->raycastPhysics3D(
                    ctx.getInput("Origin").asVec3(),
                    ctx.getInput("Direction").asVec3(),
                    ctx.getInput("MaxDistance").asFloat()
                );
            }
            ctx.setOutput("Hit", PortValue::makeBool(hit.hit));
            ctx.setOutput("Entity", PortValue::makeEntityId(hit.entityId));
            ctx.setOutput("HitPoint", PortValue::makeVec3(hit.point));
            ctx.setOutput("Normal", PortValue::makeVec3(hit.normal));
            ctx.setOutput("Distance", PortValue::makeFloat(hit.distance));
            ctx.triggerExec("Out");
        }
    });

    // --- Physics2D Actions ---
    registry.registerNode({
        "Physics2D:ApplyLinearImpulse", "2D Apply Impulse", "Physics",
        "Applies a 2D pixel-space impulse to a CharacterBody2D.", false, false,
        {
            PortSpec::exec("In"),
            PortSpec::integer("Node2DId", 1),
            PortSpec::floating("ImpulseX", 0.0f),
            PortSpec::floating("ImpulseY", -320.0f)
        },
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::Node2DId nid = resolvePhysicsNode2D(ctx);
                if (nid.isValid()) {
                    ctx.sceneBridge->applyPhysicsImpulse2D(
                        nid,
                        {ctx.getInput("ImpulseX").asFloat(), ctx.getInput("ImpulseY").asFloat()}
                    );
                }
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics2D:SetVelocity", "2D Set Velocity", "Physics",
        "Sets 2D linear velocity (px/s) on a CharacterBody2D.", false, false,
        {
            PortSpec::exec("In"),
            PortSpec::integer("Node2DId", 1),
            PortSpec::floating("VelX", 0.0f),
            PortSpec::floating("VelY", 0.0f)
        },
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::Node2DId nid = resolvePhysicsNode2D(ctx);
                if (nid.isValid()) {
                    ctx.sceneBridge->setPhysicsVelocity2D(
                        nid,
                        {ctx.getInput("VelX").asFloat(), ctx.getInput("VelY").asFloat()}
                    );
                }
            }
            ctx.triggerExec("Out");
        }
    });

    // --- Pure Physics Queries ---
    registry.registerNode({
        "Physics:GetVelocity", "Get Physics Velocity", "Physics",
        "Returns current 3D and 2D linear velocity for an Entity or Node2D.", true, true,
        {PortSpec::entityId("Entity", {}), PortSpec::integer("Node2DId", 0)},
        {PortSpec::vec3("Velocity3D", {}), PortSpec::floating("Vel2DX", 0.0f), PortSpec::floating("Vel2DY", 0.0f)},
        [](NodeExecutionContext& ctx) {
            core::Vec3 v3{};
            core::Vec2 v2{};
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId eid = resolvePhysicsEntity(ctx);
                if (eid.isValid()) {
                    if (auto vel3 = ctx.sceneBridge->getPhysicsVelocity3D(eid)) {
                        v3 = *vel3;
                    }
                }
                const core::Node2DId nid = resolvePhysicsNode2D(ctx);
                if (nid.isValid()) {
                    if (auto vel2 = ctx.sceneBridge->getPhysicsVelocity2D(nid)) {
                        v2 = *vel2;
                    }
                }
            }
            ctx.setOutput("Velocity3D", PortValue::makeVec3(v3));
            ctx.setOutput("Vel2DX", PortValue::makeFloat(v2.x));
            ctx.setOutput("Vel2DY", PortValue::makeFloat(v2.y));
        }
    });

    registry.registerNode({
        "Physics:IsGrounded", "Is Physics Grounded", "Physics",
        "Returns whether the 3D RigidBody or 2D CharacterBody2D is touching ground.", true, true,
        {PortSpec::entityId("Entity", {}), PortSpec::integer("Node2DId", 0)},
        {PortSpec::boolean("Grounded3D", false), PortSpec::boolean("Grounded2D", false)},
        [](NodeExecutionContext& ctx) {
            bool g3 = false;
            bool g2 = false;
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId eid = resolvePhysicsEntity(ctx);
                if (eid.isValid()) {
                    g3 = ctx.sceneBridge->isPhysicsGrounded3D(eid);
                }
                const core::Node2DId nid = resolvePhysicsNode2D(ctx);
                if (nid.isValid()) {
                    g2 = ctx.sceneBridge->isPhysicsGrounded2D(nid);
                }
            }
            ctx.setOutput("Grounded3D", PortValue::makeBool(g3));
            ctx.setOutput("Grounded2D", PortValue::makeBool(g2));
        }
    });
}

} // namespace irrcry::graph
