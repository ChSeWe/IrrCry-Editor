#pragma once

#include "core/Types.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::core {

enum class ScriptVarType : std::uint8_t {
    Float = 0,
    Int,
    Bool,
    String
};

struct ExportedScriptVar {
    std::string name;
    ScriptVarType type{ScriptVarType::Float};
    std::string defaultValueStr{"0"};
    float floatVal{0.0f};
    int intVal{0};
    bool boolVal{false};
    std::string strVal;
};

struct ScriptExecutionHost {
    Node2DId selfId;
    Vec2 positionPx;
    float rotationDeg{0.0f};
    Vec2 velocityPx;
    bool onFloor{false};
    std::function<void(const std::string& clip)> playAnim;
    std::function<void(const std::string& signalName, const std::string& payload)> emitSignal;
    std::function<void(const std::string& msg)> logPrint;
};

/**
 * @brief Lightweight Godot-inspired GDScript/C# embedded script parser & interpreter
 *        supporting `@export var`, `var`, `func _ready():`, `func _process(dt):`,
 *        position/rotation math, `move_and_slide()`, `play_anim()`, and `emit_signal()`.
 */
class Script2DVM final {
public:
    static std::vector<ExportedScriptVar> parseExports(const std::string& sourceCode);

    static bool executeLifecycleFunction(
        const std::string& sourceCode,
        const std::string& funcName,
        float deltaSec,
        std::unordered_map<std::string, std::string>& runtimeOverrides,
        ScriptExecutionHost& host,
        std::string* outError = nullptr
    );
};

} // namespace irrcry::core
