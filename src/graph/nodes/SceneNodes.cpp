#include "graph/NodeRegistry.h"

namespace irrcry::graph {

namespace {
core::EntityId resolveTargetEntity(NodeExecutionContext& ctx) {
    const core::EntityId portId = ctx.getInput("Entity").asEntityId();
    return portId.isValid() ? portId : ctx.node.targetEntityId;
}
} // namespace

void registerSceneNodes(NodeRegistry& registry) {
    // Scene:GetPosition
    registry.registerNode({
        "Scene:GetPosition", "Get Position", "Scene", "Reads entity world position via SceneBridge.", true, true,
        {PortSpec::entityId("Entity", {})},
        {PortSpec::vec3("Position", {})},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                if (const auto pos = ctx.sceneBridge->getEntityPosition(resolveTargetEntity(ctx))) {
                    ctx.setOutput("Position", PortValue::makeVec3(*pos));
                    return;
                }
            }
            ctx.setOutput("Position", PortValue::makeVec3({}));
        }
    });

    // Scene:SetPosition
    registry.registerNode({
        "Scene:SetPosition", "Set Position", "Scene", "Sets entity world position via SceneBridge.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Position", {})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolveTargetEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->setEntityPosition(id, ctx.getInput("Position").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    // Scene:GetRotation
    registry.registerNode({
        "Scene:GetRotation", "Get Rotation", "Scene", "Reads entity Euler rotation (degrees).", true, true,
        {PortSpec::entityId("Entity", {})},
        {PortSpec::vec3("Rotation", {})},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                if (const auto rot = ctx.sceneBridge->getEntityRotation(resolveTargetEntity(ctx))) {
                    ctx.setOutput("Rotation", PortValue::makeVec3(*rot));
                    return;
                }
            }
            ctx.setOutput("Rotation", PortValue::makeVec3({}));
        }
    });

    // Scene:SetRotation
    registry.registerNode({
        "Scene:SetRotation", "Set Rotation", "Scene", "Sets entity Euler rotation (degrees).", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Rotation", {})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolveTargetEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->setEntityRotation(id, ctx.getInput("Rotation").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    // Scene:Rotate
    registry.registerNode({
        "Scene:Rotate", "Rotate Entity", "Scene", "Adds Euler delta (deg/sec * DeltaTime or direct Delta) to rotation.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("DeltaDeg", {0.0f, 45.0f, 0.0f}), PortSpec::floating("Scale", 1.0f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolveTargetEntity(ctx);
                if (id.isValid()) {
                    if (const auto cur = ctx.sceneBridge->getEntityRotation(id)) {
                        const core::Vec3 delta = ctx.getInput("DeltaDeg").asVec3();
                        const float scale = ctx.getInput("Scale").asFloat();
                        ctx.sceneBridge->setEntityRotation(id, *cur + (delta * scale));
                    }
                }
            }
            ctx.triggerExec("Out");
        }
    });

    // Scene:SetVisible
    registry.registerNode({
        "Scene:SetVisible", "Set Visible", "Scene", "Shows or hides an entity by EntityId.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::boolean("Visible", true)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolveTargetEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->setEntityVisible(id, ctx.getInput("Visible").asBool());
                }
            }
            ctx.triggerExec("Out");
        }
    });
}

} // namespace irrcry::graph
