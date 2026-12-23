#include "core/CVarSystem.h"
#include "core/Logger.h"
#include "graph/NodeRegistry.h"
#if defined(IRCRY_HAS_EVENTS) && IRCRY_HAS_EVENTS
#include "events/LevelEventSystem.h"
#endif

#include <charconv>
#include <iomanip>
#include <sstream>
#include <vector>

namespace irrcry::graph {

namespace {

core::EntityId resolveTargetEntity(NodeExecutionContext& ctx) {
    const core::EntityId portId = ctx.getInput("Entity").asEntityId();
    return portId.isValid() ? portId : ctx.node.targetEntityId;
}

std::vector<float> parseFloatArray(const std::string& encoded) {
    std::vector<float> values;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const std::size_t comma = encoded.find(',', start);
        const std::string token = (comma == std::string::npos)
            ? encoded.substr(start)
            : encoded.substr(start, comma - start);
        if (!token.empty()) {
            try {
                values.push_back(std::stof(token));
            } catch (...) {
                values.push_back(0.0f);
            }
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return values;
}

std::string encodeFloatArray(const std::vector<float>& values) {
    std::ostringstream oss;
    oss << std::setprecision(5);
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) oss << ',';
        oss << values[i];
    }
    return oss.str();
}

} // namespace

void registerGameplayNodes(NodeRegistry& registry) {
    // --- Physics ---
    registry.registerNode({
        "Physics:ApplyImpulse", "Apply Impulse", "Physics",
        "Applies a physical velocity impulse to an entity with a RigidBody.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Impulse", {0.0f, 8.0f, 0.0f})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolveTargetEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->applyPhysicsImpulse(id, ctx.getInput("Impulse").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Physics:TriggerEvent", "On Trigger Volume", "Physics",
        "Fires when a matching TriggerVolume emits an event.", false, false,
        {PortSpec::str("EventName", "OnTrigger")},
        {PortSpec::exec("Out"), PortSpec::entityId("SourceEntity", {}), PortSpec::str("EventName", ""), PortSpec::str("Payload", "")},
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    // --- Audio (ACE) ---
    registry.registerNode({
        "Audio:Play", "Play Audio Trigger", "Audio",
        "Plays an ACE audio trigger optionally attached to a 3D entity.", true, false,
        {PortSpec::exec("In"), PortSpec::str("TriggerName", "Play_Ambient"), PortSpec::entityId("Entity", {})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->playAudioTrigger(
                    ctx.getInput("TriggerName").asString(),
                    resolveTargetEntity(ctx)
                );
            }
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Audio:Stop", "Stop Audio Trigger", "Audio",
        "Stops an active ACE audio trigger.", false, false,
        {PortSpec::exec("In"), PortSpec::str("TriggerName", "Play_Ambient")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->stopAudioTrigger(ctx.getInput("TriggerName").asString());
            }
            ctx.triggerExec("Out");
        }
    });

    // --- Environment ---
    registry.registerNode({
        "Env:SetTimeOfDay", "Set Time Of Day", "Environment",
        "Updates Environment Time-of-Day (0..24h).", false, false,
        {PortSpec::exec("In"), PortSpec::floating("Hours", 14.0f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->setEnvironmentTimeOfDay(ctx.getInput("Hours").asFloat());
            }
            ctx.triggerExec("Out");
        }
    });

    // --- UI / Scaleform HUD ---
    registry.registerNode({
        "UI:ShowMessage", "Show HUD Message", "UI",
        "Displays a Scaleform/HUD banner overlay in the viewport.", false, false,
        {PortSpec::exec("In"), PortSpec::str("Text", "Objective Updated"), PortSpec::floating("Duration", 3.0f)},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            const std::string text = ctx.getInput("Text").asString();
            const float dur = ctx.getInput("Duration").asFloat();
            if (ctx.sceneBridge != nullptr) {
                ctx.sceneBridge->showHudMessage(text, dur);
            }
            core::Logger::instance().info("[UI/HUD] " + text);
            ctx.triggerExec("Out");
        }
    });

    // --- AI ---
    registry.registerNode({
        "AI:SetTarget", "AI Set Move Target", "AI",
        "Commands an AI entity to navigate to a target world position via MNM.", true, false,
        {PortSpec::exec("In"), PortSpec::entityId("Entity", {}), PortSpec::vec3("Target", {0.0f, 1.0f, 0.0f})},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.sceneBridge != nullptr) {
                const core::EntityId id = resolveTargetEntity(ctx);
                if (id.isValid()) {
                    ctx.sceneBridge->setAITarget(id, ctx.getInput("Target").asVec3());
                }
            }
            ctx.triggerExec("Out");
        }
    });

    // --- CVars ---
    registry.registerNode({
        "CVar:Set", "Set CVar", "Console",
        "Sets a console variable at runtime.", false, false,
        {PortSpec::exec("In"), PortSpec::str("Name", "e_timeOfDay"), PortSpec::str("Value", "14.0")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            core::CVarSystem::instance().setFromString(
                ctx.getInput("Name").asString(),
                ctx.getInput("Value").asString()
            );
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "CVar:GetFloat", "Get CVar (Float)", "Console",
        "Reads a float CVar value.", false, true,
        {PortSpec::str("Name", "e_timeOfDay")},
        {PortSpec::floating("Value", 0.0f)},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("Value", PortValue::makeFloat(
                core::CVarSystem::instance().getFloat(ctx.getInput("Name").asString(), 0.0f)
            ));
        }
    });

    // --- Schematyc-Style Signals, Arrays & State Machine ---
    registry.registerNode({
        "Signal:Listen", "Signal Listener", "Schematyc",
        "Receives named Schematyc/Gameplay signals.", false, false,
        {PortSpec::str("EventName", "OnSignal")},
        {PortSpec::exec("Out"), PortSpec::entityId("SourceEntity", {}), PortSpec::str("EventName", ""), PortSpec::str("Payload", "")},
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Signal:Emit", "Emit Signal", "Schematyc",
        "Emits a named Schematyc signal to all matching Signal Listeners.", true, false,
        {PortSpec::exec("In"), PortSpec::str("EventName", "OnSignal"), PortSpec::entityId("Entity", {}), PortSpec::str("Payload", "")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.emitEvent) {
                ctx.emitEvent(
                    ctx.getInput("EventName").asString(),
                    resolveTargetEntity(ctx),
                    ctx.getInput("Payload").asString()
                );
            }
            ctx.triggerExec("Out");
        }
    });

    // Rev. 5/6 canonical event names share the same EventBus-backed behavior.
    registry.registerNode({
        "Event:OnReceive", "On Receive Event", "Events",
        "Receives a named event from C++, input, physics, audio or another graph.", false, false,
        {PortSpec::str("EventName", "OnEvent")},
        {PortSpec::exec("Out"), PortSpec::entityId("SourceEntity", {}), PortSpec::str("EventName", ""), PortSpec::str("Payload", "")},
        [](NodeExecutionContext& ctx) { ctx.triggerExec("Out"); }
    });
    registry.registerNode({
        "Event:Send", "Send Event", "Events",
        "Publishes a named event to the shared EventBus and local graph listeners.", true, false,
        {PortSpec::exec("In"), PortSpec::str("EventName", "OnEvent"), PortSpec::entityId("Entity", {}), PortSpec::str("Payload", "")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            if (ctx.emitEvent) ctx.emitEvent(ctx.getInput("EventName").asString(), resolveTargetEntity(ctx), ctx.getInput("Payload").asString());
            ctx.triggerExec("Out");
        }
    });

    registry.registerNode({
        "Schematyc:ArrayPush", "Array Push (Float)", "Schematyc",
        "Appends a float value to a serialized Float Array string.", false, true,
        {PortSpec::str("Array", ""), PortSpec::floating("Value", 0.0f)},
        {PortSpec::str("OutArray", ""), PortSpec::integer("Length", 0)},
        [](NodeExecutionContext& ctx) {
            auto arr = parseFloatArray(ctx.getInput("Array").asString());
            arr.push_back(ctx.getInput("Value").asFloat());
            ctx.setOutput("OutArray", PortValue::makeString(encodeFloatArray(arr)));
            ctx.setOutput("Length", PortValue::makeInt(static_cast<std::int64_t>(arr.size())));
        }
    });

    registry.registerNode({
        "Schematyc:ArrayGet", "Array Get (Float)", "Schematyc",
        "Reads element at Index from a serialized Float Array string.", false, true,
        {PortSpec::str("Array", ""), PortSpec::integer("Index", 0)},
        {PortSpec::floating("Value", 0.0f), PortSpec::integer("Length", 0), PortSpec::boolean("Valid", false)},
        [](NodeExecutionContext& ctx) {
            const auto arr = parseFloatArray(ctx.getInput("Array").asString());
            const std::int64_t idx = ctx.getInput("Index").asInt();
            const bool valid = idx >= 0 && static_cast<std::size_t>(idx) < arr.size();
            ctx.setOutput("Value", PortValue::makeFloat(valid ? arr[static_cast<std::size_t>(idx)] : 0.0f));
            ctx.setOutput("Length", PortValue::makeInt(static_cast<std::int64_t>(arr.size())));
            ctx.setOutput("Valid", PortValue::makeBool(valid));
        }
    });

    registry.registerNode({
        "Schematyc:StateSwitch", "State Machine Node", "Schematyc",
        "Tracks active state and fires Enter/Exit transitions.", false, false,
        {PortSpec::exec("In"), PortSpec::integer("State", 0), PortSpec::integer("MatchState", 1)},
        {PortSpec::exec("OnEnter"), PortSpec::exec("OnStay"), PortSpec::exec("OnExit"), PortSpec::boolean("IsActive", false)},
        [](NodeExecutionContext& ctx) {
            const std::int64_t state = ctx.getInput("State").asInt();
            const std::int64_t match = ctx.getInput("MatchState").asInt();
            const bool nowActive = (state == match);
            const bool wasActive = ctx.getStateBool ? ctx.getStateBool("active", false) : false;
            if (ctx.setStateBool) {
                ctx.setStateBool("active", nowActive);
            }
            ctx.setOutput("IsActive", PortValue::makeBool(nowActive));
            if (nowActive && !wasActive) {
                ctx.triggerExec("OnEnter");
            } else if (nowActive && wasActive) {
                ctx.triggerExec("OnStay");
            } else if (!nowActive && wasActive) {
                ctx.triggerExec("OnExit");
            }
        }
    });

#if defined(IRCRY_HAS_EVENTS) && IRCRY_HAS_EVENTS
    registry.registerNode({
        "Events:Condition", "Condition (Event)", "Events",
        "Evaluates a boolean predicate and publishes this node's stable ID as a Flow Graph condition point for Level Events.",
        false, false,
        {PortSpec::exec("In"), PortSpec::boolean("Condition", false)},
        {PortSpec::exec("True"), PortSpec::exec("False"), PortSpec::boolean("Passed", false), PortSpec::integer("PointId", 0)},
        [](NodeExecutionContext& ctx) {
            const bool passed = ctx.getInput("Condition").asBool();
            const std::uint64_t pointId = ctx.node.id.value;
            events::publishFlowGraphConditionPoint(pointId, passed);
            ctx.setOutput("Passed", PortValue::makeBool(passed));
            ctx.setOutput("PointId", PortValue::makeInt(static_cast<std::int64_t>(pointId)));
            if (ctx.emitEvent) {
                ctx.emitEvent("FlowGraphCondition", resolveTargetEntity(ctx),
                              std::to_string(pointId) + (passed ? ":true" : ":false"));
            }
            ctx.triggerExec(passed ? "True" : "False");
        }
    });
#endif
}

} // namespace irrcry::graph
