// TestGameScriptsA.cpp — Rev. 11 native GameScripts test module (baseline build).
// Exports the Rev. 11 module ABI with one class; every tick adds 1 to tickCount.
#include "scripting/NativeScriptRuntime.h"

#include <cstdint>
#include <cstring>

namespace {

using namespace irrcry;

// Test class GUID: aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee
class SpinningDrone final {
public:
    // SerializeFields (mirrors the registry definition used by the test)
    float patrolSpeed{55.0f};
    std::int64_t scanCount{0};
    bool armed{false};
    core::Vec3 home{0.0f, 1.0f, 0.0f};

    // Runtime state carried across hot reloads
    std::uint64_t tickCount{0};
    std::uint64_t initCount{0};
    std::uint64_t collisionCount{0};
    std::uint64_t destroyCount{0};
    std::uint64_t lastSelf{0};
    std::uint64_t lastEventCounter{0};
    bool sawEvent{false};

    void on_init(const scripting::ScriptContext& ctx) { (void)ctx; ++initCount; }
    void on_tick(const scripting::ScriptContext& ctx, double) {
        ++tickCount;
        lastSelf = ctx.self.value;
        ctx.emitEvent("DroneTicked", tickCount);
    }
    void on_fixed_tick(const scripting::ScriptContext&, double) {}
    void on_collision_enter(const scripting::ScriptContext&, core::EntityId) { ++collisionCount; }
    void on_destroy(const scripting::ScriptContext&) { ++destroyCount; }
    void blink(bool enabled, float) { scanCount += enabled ? 1 : 0; }
    static bool invokeCustomFunction(SpinningDrone& instance, const scripting::ScriptContext&,
                                     const char* functionName, const scripting::ScriptValue* arguments,
                                     std::size_t argumentCount) noexcept {
        if (functionName == nullptr || std::strcmp(functionName, "blink") != 0 ||
            arguments == nullptr || argumentCount != 2 ||
            arguments[0].type != scripting::ScriptPropertyType::Bool ||
            arguments[1].type != scripting::ScriptPropertyType::Float) return false;
        instance.blink(arguments[0].boolValue, arguments[1].floatValue);
        return true;
    }
};
static_assert(std::is_trivially_copyable_v<SpinningDrone>);

const assetfmt::Guid kClassGuid{"aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"};

} // namespace

extern "C" std::uint32_t irrcry_script_module_abi() {
    return scripting::kNativeScriptModuleAbi;
}

extern "C" const scripting::NativeScriptClassEntry* irrcry_script_module_classes(std::uint32_t* count) {
    static const scripting::NativeScriptClassEntry kEntries[] = {
        scripting::makeNativeScriptClassEntry<SpinningDrone>(kClassGuid, "SpinningDrone"),
    };
    if (count != nullptr) *count = 1;
    return kEntries;
}
