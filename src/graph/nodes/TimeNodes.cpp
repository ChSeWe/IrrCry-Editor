#include "graph/NodeRegistry.h"

namespace irrcry::graph {

void registerTimeNodes(NodeRegistry& registry) {
    // Time:OnStart
    registry.registerNode({
        "Time:OnStart", "On Start", "Time", "Fires once when graph simulation starts.", false, false,
        {},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            ctx.triggerExec("Out");
        }
    });

    // Time:OnTick
    registry.registerNode({
        "Time:OnTick", "On Tick", "Time", "Fires every simulation frame with DeltaTime and Elapsed.", false, false,
        {},
        {PortSpec::exec("Out"), PortSpec::floating("DeltaTime", 0.0f), PortSpec::floating("Elapsed", 0.0f)},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("DeltaTime", PortValue::makeFloat(ctx.deltaTime));
            ctx.setOutput("Elapsed", PortValue::makeFloat(ctx.elapsedTime));
            ctx.triggerExec("Out");
        }
    });

    // Time:Delay
    registry.registerNode({
        "Time:Delay", "Delay", "Time", "Delays Exec Out by Duration seconds.", false, false,
        {PortSpec::exec("In"), PortSpec::floating("Duration", 1.0f)},
        {PortSpec::exec("Completed")},
        [](NodeExecutionContext& ctx) {
            if (ctx.triggeredInputPort == "In") {
                ctx.setStateBool("active", true);
                ctx.setStateFloat("remaining", ctx.getInput("Duration").asFloat());
                return;
            }

            if (ctx.triggeredInputPort == "__tick__" && ctx.getStateBool("active", false)) {
                const float remaining = ctx.getStateFloat("remaining", 0.0f) - ctx.deltaTime;
                if (remaining <= 0.0f) {
                    ctx.setStateBool("active", false);
                    ctx.setStateFloat("remaining", 0.0f);
                    ctx.triggerExec("Completed");
                } else {
                    ctx.setStateFloat("remaining", remaining);
                }
            }
        }
    });
}

} // namespace irrcry::graph
