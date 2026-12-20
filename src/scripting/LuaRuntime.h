#pragma once
#include "scripting/ScriptBindingRegistry.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#if IRRCRY_HAVE_LUA

struct lua_State;

namespace irrcry::scripting {

/**
 * Rev. 11 Lua 5.4 script backend. One shared sandboxed lua_State hosts every class;
 * instances are tables with the class as metatable and their SerializeField
 * overrides on the instance table.
 *
 * - Sandbox: os/io/package/require/load/loadfile/dofile are removed; print is
 *   routed to the host bridge instead of stdout. Classes cannot reach the file
 *   system or host processes.
 * - Hot reload: loadClassSource replaces the class table and rebuilds every live
 *   instance of that class, carrying all instance fields over.
 * - GC budget: runGcFrameBudget() runs incremental collection steps until the
 *   configured per-frame time budget (default 0.3 ms) is exhausted.
 * - Error budget: an instance whose lifecycle hook fails maxErrorsPerInstance
 *   times is disabled instead of spamming the frame loop.
 *
 * Not thread-safe: drive it from one thread (the script tick owner).
 */
struct LuaRuntimeConfig final {
    double gcBudgetMs{0.3};
    std::uint32_t maxErrorsPerInstance{16};
};

class LuaRuntime final {
public:
    using Config = LuaRuntimeConfig;
    using LogSink = std::function<void(std::string_view message)>;

    LuaRuntime(const ScriptBindingRegistry* registry, Config config = {}, LogSink logSink = nullptr,
               std::string* error = nullptr);
    ~LuaRuntime();
    LuaRuntime(const LuaRuntime&) = delete;
    LuaRuntime& operator=(const LuaRuntime&) = delete;

    /** Compiles the class source; live instances keep their state across the swap. */
    bool loadClassSource(const assetfmt::Guid& classGuid, std::string_view source, std::string* error = nullptr);
    /** Loads a class from .elua precompiled bytecode (compileLuaBytecode output). */
    bool loadClassBytecode(const assetfmt::Guid& classGuid, std::span<const std::byte> bytecode,
                           std::string* error = nullptr);
    /** Reloads only when the file's mtime/size changed since the last load. */
    bool loadClassFileIfChanged(const assetfmt::Guid& classGuid, const std::filesystem::path& file,
                                std::string* error = nullptr);

    [[nodiscard]] bool hasClass(const assetfmt::Guid& classGuid) const noexcept;
    [[nodiscard]] std::size_t classCount() const noexcept;
    [[nodiscard]] std::size_t instanceCount() const noexcept;
    [[nodiscard]] std::uint64_t classRevision(const assetfmt::Guid& classGuid) const noexcept;

    std::uint64_t createInstance(const assetfmt::Guid& classGuid, const ScriptComponentData& data,
                                 std::uint64_t entityId, std::string* error = nullptr);
    void destroyInstance(std::uint64_t handle) noexcept;
    [[nodiscard]] bool hasInstance(std::uint64_t handle) const noexcept;
    /** Instances stop being dispatched once their error budget is exhausted. */
    [[nodiscard]] bool instanceActive(std::uint64_t handle) const noexcept;
    [[nodiscard]] std::uint32_t instanceErrorCount(std::uint64_t handle) const noexcept;
    /** Reads the live SerializeField values back (used by DSJ-FBS persistence). */
    bool captureInstanceProperties(std::uint64_t handle, ScriptComponentData& data, std::string* error = nullptr) const;

    void onInit(std::uint64_t handle, const ScriptContext& ctx);
    void onTick(std::uint64_t handle, const ScriptContext& ctx);
    void onFixedTick(std::uint64_t handle, const ScriptContext& ctx);
    void onCollisionEnter(std::uint64_t handle, const ScriptContext& ctx);
    void onDestroy(std::uint64_t handle, const ScriptContext& ctx);

    /** Incremental GC steps until the frame budget is spent; returns steps executed. */
    std::uint64_t runGcFrameBudget();

    /** Routing for ctx:emit_event and sandboxed print; internal, updated per dispatch. */
    struct HostBridge final {
        void* user{nullptr};
        void (*emit)(void* user, const char* eventName, std::uint64_t entityValue){nullptr};
    };

private:
    struct ClassState {
        assetfmt::Guid classGuid{};
        int tableRef{-1}; // LUA_REGISTRYINDEX ref of the class table
        std::uint64_t revision{1};
        std::filesystem::file_time_type written{};
        std::uintmax_t sourceSize{};
    };
    struct Instance {
        std::uint64_t handle{};
        assetfmt::Guid classGuid{};
        std::uint64_t entityId{};
        int tableRef{-1};
        std::uint32_t errors{};
        bool active{true};
    };

    bool loadClassChunk(const assetfmt::Guid& classGuid, const char* loaderTag,
                        const std::function<bool()>& loadAndExecute, std::string* error);
    void rebuildInstances(const assetfmt::Guid& classGuid);
    bool pushInstanceValue(const ScriptValue& value, std::string* error);
    [[nodiscard]] bool pullInstanceValue(const Instance& instance, const std::string& fieldName,
                                         ScriptPropertyType type, ScriptValue& out, std::string* error) const;
    void dispatch(std::uint64_t handle, const char* hookName, bool passDeltaSeconds, bool passOther,
                  const ScriptContext& ctx);
    void recordInstanceError(Instance& instance, const char* hookName);

    const ScriptBindingRegistry* registry_{nullptr};
    Config config_{};
    LogSink logSink_;
    lua_State* lua_{nullptr};
    int contextTableRef_{-1};
    HostBridge bridge_{};
    std::unordered_map<assetfmt::Guid, ClassState, GuidHash> classes_;
    std::unordered_map<std::uint64_t, Instance> instances_;
    std::uint64_t nextHandle_{1};
    std::uint64_t gcSteps_{};
    std::string lastError_;
};

/** Compiles Lua source to .elua bytecode for .epak export (stripped debug info). */
bool compileLuaBytecode(std::string_view source, std::vector<std::byte>& out, std::string* error = nullptr);

} // namespace irrcry::scripting

#endif // IRRCRY_HAVE_LUA
