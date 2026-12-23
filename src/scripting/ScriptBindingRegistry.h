#pragma once
#include "assets_format/EAsset.h"
#include "core/Types.h"

#include <cstdint>
#include <cstddef>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace irrcry::scripting {

/** FNV-1a over the raw GUID bytes; usable as unordered_map/hash key for assetfmt::Guid. */
struct GuidHash final {
    std::size_t operator()(const assetfmt::Guid& guid) const noexcept {
        std::size_t h = 1469598103934665603ull;
        for (auto byte : guid.bytes) { h ^= byte; h *= 1099511628211ull; }
        return h;
    }
};

/** Property types exposed to Lua/native scripts and the Qt6 inspector. */
enum class ScriptPropertyType : std::uint8_t {
    Float = 0, Int, Bool, Vec2, Vec3, EntityGuid, AssetGuid
};
[[nodiscard]] const char* toString(ScriptPropertyType type) noexcept;
[[nodiscard]] std::optional<ScriptPropertyType> parsePropertyType(std::string_view text) noexcept;

/** Script backend a class implementation targets. */
enum class ScriptBackend : std::uint8_t { NativeCpp = 0, Lua };
[[nodiscard]] const char* toString(ScriptBackend backend) noexcept;

/** Base classes offered by the graph-class editor. */
enum class ScriptClassBase : std::uint8_t {
    EntityBehaviour = 0, Component, StateMachine, PureObject
};
[[nodiscard]] const char* toString(ScriptClassBase base) noexcept;
[[nodiscard]] std::optional<ScriptClassBase> parseClassBase(std::string_view text) noexcept;

/** Lifecycle hooks every backend may implement. */
enum class LifecycleHook : std::uint8_t {
    OnInit = 0, OnTick, OnFixedTick, OnCollisionEnter, OnDestroy
};
[[nodiscard]] const char* toString(LifecycleHook hook) noexcept;
[[nodiscard]] std::size_t lifecycleHookCount() noexcept;

class ScriptBindingRegistry;

/**
 * Tagged script property value. One struct for every property type keeps the value
 * trivially copyable, which lets .elbin SCRP blobs and the DSJ-FBS journal store
 * properties without runtime type lookups.
 */
struct ScriptValue final {
    ScriptPropertyType type{ScriptPropertyType::Float};
    float floatValue{};
    std::int64_t intValue{};
    bool boolValue{};
    core::Vec2 vec2Value;
    core::Vec3 vec3Value;
    assetfmt::Guid guidValue; // EntityGuid or AssetGuid depending on type

    [[nodiscard]] static ScriptValue makeFloat(float v) noexcept { ScriptValue s; s.type = ScriptPropertyType::Float; s.floatValue = v; return s; }
    [[nodiscard]] static ScriptValue makeInt(std::int64_t v) noexcept { ScriptValue s; s.type = ScriptPropertyType::Int; s.intValue = v; return s; }
    [[nodiscard]] static ScriptValue makeBool(bool v) noexcept { ScriptValue s; s.type = ScriptPropertyType::Bool; s.boolValue = v; return s; }
    [[nodiscard]] static ScriptValue makeVec2(core::Vec2 v) noexcept { ScriptValue s; s.type = ScriptPropertyType::Vec2; s.vec2Value = v; return s; }
    [[nodiscard]] static ScriptValue makeVec3(core::Vec3 v) noexcept { ScriptValue s; s.type = ScriptPropertyType::Vec3; s.vec3Value = v; return s; }
    [[nodiscard]] static ScriptValue makeEntityGuid(core::EntityId id) noexcept { ScriptValue s; s.type = ScriptPropertyType::EntityGuid; s.intValue = static_cast<std::int64_t>(id.value); return s; }
    [[nodiscard]] static ScriptValue makeAssetGuid(assetfmt::Guid guid) noexcept { ScriptValue s; s.type = ScriptPropertyType::AssetGuid; s.guidValue = guid; return s; }
    friend bool operator==(const ScriptValue&, const ScriptValue&) noexcept = default;
};

/** A SerializeField of a script class. */
struct ScriptField final {
    std::string name;
    ScriptPropertyType type{ScriptPropertyType::Float};
    ScriptValue defaultValue;
};

/** A custom function exposed by a script class (name plus parameter signature). */
struct ScriptFunction final {
    std::string name;
    std::vector<ScriptPropertyType> parameterTypes;
};

/** An event the class can emit or listen to; surfaced in the Qt6 inspector. */
struct ScriptEvent final {
    std::string name;
};

/** A user-defined script class registered from .eclass or generated C++ code. */
struct ScriptClassDefinition final {
    assetfmt::Guid classGuid{};
    std::string name;
    ScriptClassBase base{ScriptClassBase::EntityBehaviour};
    assetfmt::Guid parentClassGuid{}; // zero guid = engine base; otherwise user-class inheritance
    ScriptBackend backend{ScriptBackend::NativeCpp};
    std::string sourcePath; // .lua file (Lua backend) or GameScripts module path hint (native)
    std::vector<ScriptField> serializeFields;
    std::vector<ScriptFunction> customFunctions;
    std::vector<ScriptEvent> events;
};

/**
 * Zero-allocation context handed to every script lifecycle hook. The host
 * (ScriptTickScheduler / editor runtime) fills registry/event routing once;
 * per-call fields (self, other, deltaSeconds) are set per dispatch.
 */
struct ScriptContext final {
    core::EntityId self{};
    core::EntityId other{}; // collision partner for OnCollisionEnter
    double deltaSeconds{};
    const ScriptBindingRegistry* registry{};
    void* hostUser{nullptr};
    void (*hostEmitEvent)(void* hostUser, const char* eventName, std::uint64_t entityValue){nullptr};
    /**
     * Host-side dispatch for .eclass CustomFunctions. The argument span is only
     * valid for the duration of this call; implementations must copy anything
     * they need to retain. The callback must not throw across the module boundary.
     */
    bool (*hostInvokeFunction)(void* hostUser, core::EntityId self,
                               const assetfmt::Guid& classGuid, const char* functionName,
                               const ScriptValue* arguments, std::size_t argumentCount) noexcept{nullptr};

    void emitEvent(const char* eventName, std::uint64_t entityValue = 0) const {
        if (hostEmitEvent != nullptr && eventName != nullptr) hostEmitEvent(hostUser, eventName, entityValue);
    }

    [[nodiscard]] bool invokeCustomFunction(const assetfmt::Guid& classGuid, const char* functionName,
                                            std::span<const ScriptValue> arguments) const noexcept {
        return hostInvokeFunction != nullptr && functionName != nullptr &&
               hostInvokeFunction(hostUser, self, classGuid, functionName,
                                  arguments.data(), arguments.size());
    }
};

/**
 * Rev. 11 shared bridge between the C++20 and Lua script backends, the Qt6 inspector
 * and the level formats. Registration is thread-safe; lookups return stable shared
 * handles so runtime code can keep a definition alive across re-registration.
 */
class ScriptBindingRegistry final {
public:
    /** Registers a class. Rejects empty names, invalid fields, duplicate GUIDs and inheritance cycles. */
    bool registerClass(ScriptClassDefinition definition, std::string* error = nullptr);
    [[nodiscard]] std::shared_ptr<const ScriptClassDefinition> find(const assetfmt::Guid& classGuid) const noexcept;
    [[nodiscard]] std::shared_ptr<const ScriptClassDefinition> findByName(std::string_view name) const noexcept;
    /** Root-first chain of user-class parents (the engine base itself is not included). */
    [[nodiscard]] std::vector<std::shared_ptr<const ScriptClassDefinition>> baseChain(const assetfmt::Guid& classGuid) const;
    /** Field lookup including inherited SerializeFields (nearest definition wins). */
    [[nodiscard]] std::optional<ScriptField> findField(const ScriptClassDefinition& definition, std::string_view fieldName) const;
    [[nodiscard]] std::size_t size() const noexcept;
    void clear() noexcept;

    [[nodiscard]] static bool isValidClassName(std::string_view name) noexcept;
    [[nodiscard]] static bool isValidFieldName(std::string_view name) noexcept;
    /** Field-name/type key so .elbin SCRP blobs can resolve overrides deterministically. */
    [[nodiscard]] static std::string fieldSignature(const ScriptField& field);

private:
    mutable std::shared_mutex mutex_;
    std::unordered_map<assetfmt::Guid, std::shared_ptr<ScriptClassDefinition>, GuidHash> byGuid_;
    std::unordered_map<std::string, std::shared_ptr<ScriptClassDefinition>> byName_;
};

/** JSON value helpers shared by .elevel, .eclass and the journal (core::json based). */
[[nodiscard]] std::string serializeValue(const ScriptValue& value);
[[nodiscard]] std::optional<ScriptValue> parseValue(ScriptPropertyType type, std::string_view jsonText);

/** Per-entity script assignment stored in .elevel entities and the .elbin SCRP chunk. */
struct ScriptComponentData final {
    assetfmt::Guid classGuid{};
    ScriptBackend backend{ScriptBackend::NativeCpp};
    std::uint8_t strideHint{4}; // CSSP stride 1/2/4/8; 0 = automatic classification
    std::vector<std::pair<std::string, ScriptValue>> properties; // SerializeField overrides
};

/** Applies class defaults for missing fields and validates override types. */
bool applyClassDefaults(const ScriptBindingRegistry& registry, const assetfmt::Guid& classGuid,
                        ScriptComponentData& component, std::string* error = nullptr);

} // namespace irrcry::scripting
