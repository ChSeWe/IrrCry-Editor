#pragma once
#include "scripting/ScriptBindingRegistry.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::scripting {

/** Rev. 11 GameScripts module ABI version; modules and the runtime must agree. */
inline constexpr std::uint32_t kNativeScriptModuleAbi = 2;

/**
 * One native script class exported by a GameScripts module. Instances are trivially
 * copyable so their SerializeField state can be snapshotted and restored across a
 * hot reload (and persisted through DSJ-FBS by the host).
 */
struct NativeScriptClassEntry final {
    assetfmt::Guid classGuid{};
    const char* name{nullptr};
    void* (*create)(){nullptr};
    void (*destroy)(void* instance){nullptr};
    void (*onInit)(void* instance, const ScriptContext* ctx){nullptr};
    void (*onTick)(void* instance, const ScriptContext* ctx){nullptr};
    void (*onFixedTick)(void* instance, const ScriptContext* ctx){nullptr};
    void (*onCollisionEnter)(void* instance, const ScriptContext* ctx){nullptr};
    void (*onDestroy)(void* instance, const ScriptContext* ctx){nullptr};
    /** Optional typed .eclass CustomFunctions dispatch; false means unknown name/signature. */
    bool (*invokeCustomFunction)(void* instance, const ScriptContext* ctx, const char* functionName,
                                 const ScriptValue* arguments, std::size_t argumentCount) noexcept{nullptr};
    /** Returns the required byte count when buffer==nullptr/capacity is too small. */
    std::uint32_t (*serializeState)(void* instance, std::byte* buffer, std::uint32_t capacity){nullptr};
    bool (*restoreState)(void* instance, const std::byte* buffer, std::uint32_t size){nullptr};
};

/** Builds a NativeScriptClassEntry from a generated, trivially copyable class. */
template <typename T>
[[nodiscard]] NativeScriptClassEntry makeNativeScriptClassEntry(assetfmt::Guid classGuid, const char* name) {
    static_assert(std::is_trivially_copyable_v<T>, "native script classes must stay trivially copyable");
    NativeScriptClassEntry entry{};
    entry.classGuid = classGuid;
    entry.name = name;
    entry.create = []() -> void* { return new (std::nothrow) T(); };
    entry.destroy = [](void* instance) { delete static_cast<T*>(instance); };
    entry.onInit = [](void* instance, const ScriptContext* ctx) { if (instance && ctx) static_cast<T*>(instance)->on_init(*ctx); };
    entry.onTick = [](void* instance, const ScriptContext* ctx) { if (instance && ctx) static_cast<T*>(instance)->on_tick(*ctx, ctx->deltaSeconds); };
    entry.onFixedTick = [](void* instance, const ScriptContext* ctx) { if (instance && ctx) static_cast<T*>(instance)->on_fixed_tick(*ctx, ctx->deltaSeconds); };
    entry.onCollisionEnter = [](void* instance, const ScriptContext* ctx) { if (instance && ctx) static_cast<T*>(instance)->on_collision_enter(*ctx, ctx->other); };
    entry.onDestroy = [](void* instance, const ScriptContext* ctx) { if (instance && ctx) static_cast<T*>(instance)->on_destroy(*ctx); };
    if constexpr (requires(T& object, const ScriptContext& context, const char* functionName,
                           const ScriptValue* arguments, std::size_t argumentCount) {
        T::invokeCustomFunction(object, context, functionName, arguments, argumentCount);
    }) {
        entry.invokeCustomFunction = [](void* instance, const ScriptContext* ctx, const char* functionName,
                                        const ScriptValue* arguments, std::size_t argumentCount) noexcept {
            return instance != nullptr && ctx != nullptr && functionName != nullptr &&
                   (argumentCount == 0 || arguments != nullptr) &&
                   static_cast<bool>(T::invokeCustomFunction(*static_cast<T*>(instance), *ctx,
                                                             functionName, arguments, argumentCount));
        };
    }
    entry.serializeState = [](void* instance, std::byte* buffer, std::uint32_t capacity) -> std::uint32_t {
        if (instance == nullptr) return 0;
        const auto needed = static_cast<std::uint32_t>(sizeof(T));
        if (buffer == nullptr || capacity < needed) return needed;
        std::memcpy(buffer, instance, sizeof(T));
        return needed;
    };
    entry.restoreState = [](void* instance, const std::byte* buffer, std::uint32_t size) -> bool {
        if (instance == nullptr || buffer == nullptr || size != sizeof(T)) return false;
        std::memcpy(instance, buffer, sizeof(T));
        return true;
    };
    return entry;
}

/**
 * Loads a GameScripts shared module (GameScripts.so / .dll / .dylib), verifies its
 * ABI, owns instances of its classes and reloads the module when the file on disk
 * changes — preserving every live instance's state across the reload (and offering
 * the captured state to a DSJ-FBS persistence sink).
 */
class NativeScriptRuntime final {
public:
    /** Optional persistence hook invoked with every instance state after a reload. */
    using StateSink = std::function<bool(const assetfmt::Guid& classGuid, std::uint64_t entityId,
                                         std::span<const std::byte> state)>;

    NativeScriptRuntime(std::filesystem::path modulePath, StateSink stateSink = nullptr, std::string* error = nullptr);
    ~NativeScriptRuntime();
    NativeScriptRuntime(const NativeScriptRuntime&) = delete;
    NativeScriptRuntime& operator=(const NativeScriptRuntime&) = delete;

    [[nodiscard]] bool valid() const noexcept { return module_.handle != nullptr; }
    [[nodiscard]] const std::filesystem::path& modulePath() const noexcept { return modulePath_; }
    /** Reloads the module when its file changed (mtime + size). Live state is preserved. */
    bool reloadIfChanged(std::string* error = nullptr) { return reloadIfChanged(error, false); }

    /** Creates a script instance of the given class; entityId is used for state persistence. */
    std::uint64_t createInstance(const assetfmt::Guid& classGuid, std::uint64_t entityId, std::string* error = nullptr);
    void destroyInstance(std::uint64_t handle) noexcept;
    [[nodiscard]] bool hasInstance(std::uint64_t handle) const noexcept;
    [[nodiscard]] bool hasClass(const assetfmt::Guid& classGuid) const noexcept;
    [[nodiscard]] std::size_t classCount() const noexcept { return module_.entries.size(); }
    [[nodiscard]] std::size_t instanceCount() const noexcept { return instances_.size(); }
    [[nodiscard]] std::uint64_t moduleVersionStamp() const noexcept { return versionStamp_; }

    /** Fills the parts of ScriptContext that are identical for every dispatch. */
    void setHostContext(const ScriptContext& base) noexcept { baseContext_ = base; }

    void onInit(std::uint64_t handle, const ScriptContext& ctx);
    void onTick(std::uint64_t handle, const ScriptContext& ctx);
    void onFixedTick(std::uint64_t handle, const ScriptContext& ctx);
    void onCollisionEnter(std::uint64_t handle, const ScriptContext& ctx);
    void onDestroy(std::uint64_t handle, const ScriptContext& ctx);
    /** Dispatches a generated .eclass custom function after exact typed-argument validation. */
    [[nodiscard]] bool invokeCustomFunction(std::uint64_t handle, const ScriptContext& ctx,
                                            const char* functionName,
                                            std::span<const ScriptValue> arguments) noexcept;

    /** Destroys all instances and unloads the module. */
    void shutdown() noexcept;

private:
    struct Instance {
        std::uint64_t handle{};
        assetfmt::Guid classGuid{};
        std::uint64_t entityId{};
        void* object{};
    };
    struct ModuleState {
        void* handle{nullptr};
        std::vector<NativeScriptClassEntry> entries;
        std::filesystem::file_time_type written{};
        std::uintmax_t size{};
    };
    void closeModule(ModuleState& module) noexcept;
    [[nodiscard]] std::filesystem::path stagedModulePath() const;
    bool reloadIfChanged(std::string* error, bool forceInitialLoad);
    [[nodiscard]] bool loadModule(const std::filesystem::path& watchedPath, const std::filesystem::path& stagedPath,
                                  ModuleState& out, std::string* error);
    /** Pointer to the NativeScriptClassEntry hook field (a function-pointer member). */
    using HookField = void (*NativeScriptClassEntry::*)(void* instance, const ScriptContext* ctx);
    void dispatch(std::uint64_t handle, const ScriptContext& ctx, HookField hook);

    std::filesystem::path modulePath_;
    std::filesystem::path activeModulePath_; // private staging copy currently mapped
    std::uint64_t loadSerial_{0};            // monotonic staging-copy counter
    StateSink stateSink_;
    ScriptContext baseContext_{};
    ModuleState module_;
    std::unordered_map<assetfmt::Guid, std::size_t, GuidHash> entryByGuid_;
    std::unordered_map<std::uint64_t, Instance> instances_;
    std::uint64_t nextHandle_{1};
    std::uint64_t versionStamp_{0}; // increments with every successful reload
};

} // namespace irrcry::scripting
