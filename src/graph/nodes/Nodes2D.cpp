#include "core/Logger.h"
#include "graph/NodeRegistry.h"

namespace irrcry::graph {

namespace {

core::Node2DId resolveNode2DId(NodeExecutionContext& ctx, const char* portName = "Node2DId") {
    const std::int64_t raw = ctx.getInput(portName).asInt();
    return raw > 0 ? core::Node2DId{static_cast<std::uint64_t>(raw)} : core::Node2DId{};
}

} // namespace

void register2DAndUnityNodes(NodeRegistry& registry) {
    // --- Godot 2D Events & Motion ---
    registry.registerNode({
        "2D:OnAreaEntered", "2D On Area Entered", "2D/Godot",
        "Fires when a CharacterBody2D enters or exits a 2D Area2D signal zone.", false, false,
        {PortSpec::str("EventName", "OnArea2DEntered")},
        {PortSpec::exec("Out"), PortSpec::entityId("SourceEntity", {}), PortSpec::str("EventName", ""), PortSpec::str("Payload", "")},
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "2D:MoveAndSlide", "2D Move And Slide", "2D/Godot",
        "Moves a CharacterBody2D in native pixels with TileMap & One-Way collision sliding.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("Node2DId", 1), PortSpec::floating("VelX", 140.0f), PortSpec::floating("VelY", 0.0f)},
        {PortSpec::exec("Out"), PortSpec::boolean("Moved", false)},
        [](NodeExecutionContext& ctx) {
            bool moved = false;
            if (ctx.sceneBridge != nullptr) {
                const float dt = (ctx.deltaTime > 0.0001f) ? ctx.deltaTime : (1.0f / 60.0f);
                moved = ctx.sceneBridge->moveAndSlide2D(
                    resolveNode2DId(ctx),
                    {ctx.getInput("VelX").asFloat(), ctx.getInput("VelY").asFloat()},
                    dt
                );
            }
            ctx.setOutput("Moved", PortValue::makeBool(moved));
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "2D:SetPosition", "2D Set Pixel Position", "2D/Godot",
        "Sets the local pixel coordinates of a Node2D.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("Node2DId", 1), PortSpec::floating("X", 240.0f), PortSpec::floating("Y", 320.0f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->setNode2DPosition(
                    resolveNode2DId(ctx),
                    {ctx.getInput("X").asFloat(), ctx.getInput("Y").asFloat()}
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "2D:GetPosition", "2D Get Pixel Position", "2D/Godot",
        "Reads the current pixel coordinates of a Node2D.", false, true,
        {PortSpec::integer("Node2DId", 1)},
        {PortSpec::floating("X", 0.0f), PortSpec::floating("Y", 0.0f), PortSpec::boolean("Valid", false)},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                if (const auto pos = ctx.sceneBridge->getNode2DPosition(resolveNode2DId(ctx))) {
                    ctx.setOutput("X", PortValue::makeFloat(pos->x));
                    ctx.setOutput("Y", PortValue::makeFloat(pos->y));
                    ctx.setOutput("Valid", PortValue::makeBool(true));
                    return;
                }
            }
            ctx.setOutput("X", PortValue::makeFloat(0.0f));
            ctx.setOutput("Y", PortValue::makeFloat(0.0f));
            ctx.setOutput("Valid", PortValue::makeBool(false));
        }
    });

    registry.registerNode({
        "2D:PlaySpriteAnim", "2D Play AnimatedSprite", "2D/Godot",
        "Switches the active clip on an AnimatedSprite2D or Sprite2D.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("Node2DId", 1), PortSpec::str("Clip", "Run")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->playSpriteAnim2D(
                    resolveNode2DId(ctx),
                    ctx.getInput("Clip").asString()
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "2D:SetTile", "2D Set TileMap Cell", "2D/Godot",
        "Modifies a TileMap cell (0=Empty, 1=Solid, 2=OneWay, 3=Hazard) and updates Auto-Tile bitmasks.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("TileMapId", 1), PortSpec::integer("CellX", 10), PortSpec::integer("CellY", 14), PortSpec::integer("TileId", 1)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->setTile2D(
                    resolveNode2DId(ctx, "TileMapId"),
                    static_cast<int>(ctx.getInput("CellX").asInt()),
                    static_cast<int>(ctx.getInput("CellY").asInt()),
                    static_cast<int>(ctx.getInput("TileId").asInt())
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "2D:AudioRandomizer", "2D AudioStreamRandomizer", "2D/Godot",
        "Plays a randomly picked trigger from CSV list with randomized pitch modulation.", false, false,
        {PortSpec::exec("In"), PortSpec::str("TriggerCsv", "Play_Step_01,Play_Step_02"), PortSpec::floating("PitchMin", 0.92f), PortSpec::floating("PitchMax", 1.08f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->playAudioRandomizer(
                    ctx.getInput("TriggerCsv").asString(),
                    ctx.getInput("PitchMin").asFloat(),
                    ctx.getInput("PitchMax").asFloat()
                );
            }
            ctx.triggerExec("Out");
        }
    });

    // --- Unity Animator / Cinemachine 2D / Shader Graph ---
    registry.registerNode({
        "Unity:AnimatorSetFloat", "Animator SetFloat", "Unity",
        "Sets a float parameter in a Unity Animator Controller state machine.", false, false,
        {PortSpec::exec("In"), PortSpec::str("Controller", "Player2D_AC"), PortSpec::str("Param", "Speed"), PortSpec::floating("Value", 1.0f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->setAnimatorFloat(
                    ctx.getInput("Controller").asString(),
                    ctx.getInput("Param").asString(),
                    ctx.getInput("Value").asFloat()
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Unity:AnimatorSetTrigger", "Animator SetTrigger", "Unity",
        "Fires a Trigger transition (including AnyState) on a Unity Animator Controller.", false, false,
        {PortSpec::exec("In"), PortSpec::str("Controller", "Player2D_AC"), PortSpec::str("Trigger", "Jump")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->triggerAnimatorEvent(
                    ctx.getInput("Controller").asString(),
                    ctx.getInput("Trigger").asString()
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Unity:SwitchCamera2D", "Cinemachine Switch Camera2D", "Unity",
        "Blends active Cinemachine Virtual Camera2D smoothly to target CameraNodeId.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("CameraNodeId", 1), PortSpec::floating("BlendSec", 0.35f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->switchVirtualCamera2D(
                    resolveNode2DId(ctx, "CameraNodeId"),
                    ctx.getInput("BlendSec").asFloat()
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Unity:SetShaderUniform", "2D Shader Uniform", "Unity",
        "Sets a CanvasItem / 2D Shader Graph uniform intensity on a 2D node.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("Node2DId", 1), PortSpec::str("Uniform", "tint"), PortSpec::floating("Value", 0.85f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->setShader2DUniform(
                    resolveNode2DId(ctx),
                    ctx.getInput("Uniform").asString(),
                    ctx.getInput("Value").asFloat()
                );
            }
            ctx.triggerExec("Out");
        }
    });
}

} // namespace irrcry::graph
