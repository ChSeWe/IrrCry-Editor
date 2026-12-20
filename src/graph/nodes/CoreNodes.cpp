#include "core/Logger.h"
#include "graph/NodeRegistry.h"

#include <cmath>

namespace irrcry::graph {

void registerCoreNodes(NodeRegistry& registry) {
    // Math:Add
    registry.registerNode({
        "Math:Add", "Add (Float)", "Math", "Returns A + B.", false, true,
        {PortSpec::floating("A", 0.0f), PortSpec::floating("B", 0.0f)},
        {PortSpec::floating("Result", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const float a = ctx.getInput("A").asFloat();
            const float b = ctx.getInput("B").asFloat();
            ctx.setOutput("Result", PortValue::makeFloat(a + b));
        }
    });

    // Math:Subtract
    registry.registerNode({
        "Math:Subtract", "Subtract (Float)", "Math", "Returns A - B.", false, true,
        {PortSpec::floating("A", 0.0f), PortSpec::floating("B", 0.0f)},
        {PortSpec::floating("Result", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const float a = ctx.getInput("A").asFloat();
            const float b = ctx.getInput("B").asFloat();
            ctx.setOutput("Result", PortValue::makeFloat(a - b));
        }
    });

    // Math:Multiply
    registry.registerNode({
        "Math:Multiply", "Multiply (Float)", "Math", "Returns A * B.", false, true,
        {PortSpec::floating("A", 1.0f), PortSpec::floating("B", 1.0f)},
        {PortSpec::floating("Result", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const float a = ctx.getInput("A").asFloat();
            const float b = ctx.getInput("B").asFloat();
            ctx.setOutput("Result", PortValue::makeFloat(a * b));
        }
    });

    // Math:Divide
    registry.registerNode({
        "Math:Divide", "Divide (Float)", "Math", "Returns A / B (safe zero guard).", false, true,
        {PortSpec::floating("A", 1.0f), PortSpec::floating("B", 1.0f)},
        {PortSpec::floating("Result", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const float a = ctx.getInput("A").asFloat();
            const float b = ctx.getInput("B").asFloat();
            ctx.setOutput("Result", PortValue::makeFloat(std::abs(b) > 1e-6f ? (a / b) : 0.0f));
        }
    });

    // Math:Sin
    registry.registerNode({
        "Math:Sin", "Sin (Radians)", "Math", "Returns sin(Angle).", false, true,
        {PortSpec::floating("Angle", 0.0f)},
        {PortSpec::floating("Result", 0.0f)},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("Result", PortValue::makeFloat(std::sin(ctx.getInput("Angle").asFloat())));
        }
    });

    // Math:MakeVec3
    registry.registerNode({
        "Math:MakeVec3", "Make Vec3", "Math", "Constructs a Vec3 from X, Y, Z.", false, true,
        {PortSpec::floating("X", 0.0f), PortSpec::floating("Y", 0.0f), PortSpec::floating("Z", 0.0f)},
        {PortSpec::vec3("Out", {})},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("Out", PortValue::makeVec3({
                ctx.getInput("X").asFloat(),
                ctx.getInput("Y").asFloat(),
                ctx.getInput("Z").asFloat()
            }));
        }
    });

    // Math:BreakVec3
    registry.registerNode({
        "Math:BreakVec3", "Break Vec3", "Math", "Splits a Vec3 into X, Y, Z.", false, true,
        {PortSpec::vec3("In", {})},
        {PortSpec::floating("X", 0.0f), PortSpec::floating("Y", 0.0f), PortSpec::floating("Z", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const core::Vec3 v = ctx.getInput("In").asVec3();
            ctx.setOutput("X", PortValue::makeFloat(v.x));
            ctx.setOutput("Y", PortValue::makeFloat(v.y));
            ctx.setOutput("Z", PortValue::makeFloat(v.z));
        }
    });

    // Logic:And
    registry.registerNode({
        "Logic:And", "AND", "Logic", "Logical A && B.", false, true,
        {PortSpec::boolean("A", false), PortSpec::boolean("B", false)},
        {PortSpec::boolean("Out", false)},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("Out", PortValue::makeBool(ctx.getInput("A").asBool() && ctx.getInput("B").asBool()));
        }
    });

    // Logic:Or
    registry.registerNode({
        "Logic:Or", "OR", "Logic", "Logical A || B.", false, true,
        {PortSpec::boolean("A", false), PortSpec::boolean("B", false)},
        {PortSpec::boolean("Out", false)},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("Out", PortValue::makeBool(ctx.getInput("A").asBool() || ctx.getInput("B").asBool()));
        }
    });

    // Logic:Not
    registry.registerNode({
        "Logic:Not", "NOT", "Logic", "Logical !In.", false, true,
        {PortSpec::boolean("In", false)},
        {PortSpec::boolean("Out", true)},
        [](NodeExecutionContext& ctx) {
            ctx.setOutput("Out", PortValue::makeBool(!ctx.getInput("In").asBool()));
        }
    });

    // Logic:Branch
    registry.registerNode({
        "Logic:Branch", "Branch (If)", "Logic", "Routes Exec to True or False based on Condition.", false, false,
        {PortSpec::exec("In"), PortSpec::boolean("Condition", true)},
        {PortSpec::exec("True"), PortSpec::exec("False")},
        [](NodeExecutionContext& ctx) {
            if (ctx.getInput("Condition").asBool()) {
                ctx.triggerExec("True");
            } else {
                ctx.triggerExec("False");
            }
        }
    });

    // Compare:Float
    registry.registerNode({
        "Compare:Float", "Compare Float", "Compare", "Compares A and B.", false, true,
        {PortSpec::floating("A", 0.0f), PortSpec::floating("B", 0.0f)},
        {PortSpec::boolean("Less", false), PortSpec::boolean("Equal", false), PortSpec::boolean("Greater", false)},
        [](NodeExecutionContext& ctx) {
            const float a = ctx.getInput("A").asFloat();
            const float b = ctx.getInput("B").asFloat();
            ctx.setOutput("Less", PortValue::makeBool(a < b));
            ctx.setOutput("Equal", PortValue::makeBool(std::abs(a - b) < 1e-5f));
            ctx.setOutput("Greater", PortValue::makeBool(a > b));
        }
    });

    // Debug:Print
    registry.registerNode({
        "Debug:Print", "Print Log", "Debug", "Logs Message to the ConsoleDock.", false, false,
        {PortSpec::exec("In"), PortSpec::str("Message", "FlowGraph Ping")},
        {PortSpec::exec("Out")},
        [](NodeExecutionContext& ctx) {
            const std::string msg = ctx.getInput("Message").asString();
            core::Logger::instance().info("[FlowGraph] " + msg);
            ctx.triggerExec("Out");
        }
    });

    // Token:Get
    registry.registerNode({
        "Token:Get", "Get Token", "Token", "Reads the current runtime value of a Graph Token.", false, true,
        {PortSpec::str("TokenName", "")},
        {PortSpec::floating("Value", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const std::string fallback = ctx.getInput("TokenName").asString();
            const PortValue val = ctx.getToken ? ctx.getToken(ctx.node.tokenId, fallback) : PortValue{};
            ctx.setOutput("Value", val);
        },
        false
    });

    // Token:Set
    registry.registerNode({
        "Token:Set", "Set Token", "Token", "Updates the runtime value of a Graph Token.", false, false,
        {PortSpec::exec("In"), PortSpec::floating("Value", 0.0f), PortSpec::str("TokenName", "")},
        {PortSpec::exec("Out"), PortSpec::floating("Value", 0.0f)},
        [](NodeExecutionContext& ctx) {
            const PortValue val = ctx.getInput("Value");
            const std::string fallback = ctx.getInput("TokenName").asString();
            if (ctx.setToken) {
                ctx.setToken(ctx.node.tokenId, fallback, val);
            }
            ctx.setOutput("Value", val);
            ctx.triggerExec("Out");
        },
        false
    });

    // Internal Module descriptors (instantiated via Graph::addModule / instantiateModuleCall)
    registry.registerNode({
        "Module:Input", "Module Inputs", "Module", "Sub-graph entry boundary.", false, false,
        {}, {}, [](NodeExecutionContext&) {}, false
    });
    registry.registerNode({
        "Module:Output", "Module Outputs", "Module", "Sub-graph exit boundary.", false, false,
        {}, {}, [](NodeExecutionContext&) {}, false
    });
    registry.registerNode({
        "Module:Call", "Module Call", "Module", "Invokes a reusable Graph Module.", false, false,
        {}, {}, [](NodeExecutionContext&) {}, false
    });
}

} // namespace irrcry::graph
