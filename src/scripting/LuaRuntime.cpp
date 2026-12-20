#include "core/Utf8Path.h"
#include "scripting/LuaRuntime.h"

#if IRRCRY_HAVE_LUA

// Some distributions (e.g. Debian's lua5.4 headers) ship the Lua headers without
// an extern "C" guard; force C linkage so references match the C-built library.
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

#include <chrono>
#include <cstring>
#include <fstream>
#include <utility>

namespace irrcry::scripting {
namespace {

int luaBridgeEmitEvent(lua_State* L) {
    const int argc = lua_gettop(L);
    if (argc < 1 || !lua_isstring(L, 1)) {
        lua_pushliteral(L, "emit_event expects an event name");
        return lua_error(L);
    }
    std::size_t nameLen = 0;
    const char* name = lua_tolstring(L, 1, &nameLen);
    if (nameLen == 0 || nameLen > 128) {
        lua_pushliteral(L, "emit_event name is empty or too long");
        return lua_error(L);
    }
    auto* bridge = static_cast<LuaRuntime::HostBridge*>(lua_touserdata(L, lua_upvalueindex(1)));
    std::uint64_t entityValue = 0;
    if (argc >= 2) entityValue = static_cast<std::uint64_t>(lua_tointegerx(L, 2, nullptr));
    if (bridge != nullptr && bridge->emit != nullptr)
        bridge->emit(bridge->user, name, entityValue);
    return 0;
}

int luaBridgePrint(lua_State* L) {
    auto* bridge = static_cast<LuaRuntime::HostBridge*>(lua_touserdata(L, lua_upvalueindex(1)));
    const int argc = lua_gettop(L);
    std::string message = "[lua] ";
    for (int i = 1; i <= argc; ++i) {
        std::size_t len = 0;
        const char* text = lua_tolstring(L, i, &len);
        if (text == nullptr) { message += "nil"; continue; }
        if (i > 1) message += '\t';
        message.append(text, len);
    }
    // Sandboxed print cannot reach stdout; route it through the event bridge so the
    // host stays observable, and return the text as an inert value.
    if (bridge != nullptr && bridge->emit != nullptr)
        bridge->emit(bridge->user, "lua.print", 0);
    lua_pushlstring(L, message.data(), message.size());
    return 1;
}

void removeGlobal(lua_State* L, const char* name) {
    lua_pushnil(L);
    lua_setglobal(L, name);
}

} // namespace

LuaRuntime::LuaRuntime(const ScriptBindingRegistry* registry, Config config, LogSink logSink, std::string* error)
    : registry_(registry), config_(config), logSink_(std::move(logSink)) {
    lua_ = luaL_newstate();
    if (lua_ == nullptr) {
        if (error) *error = "cannot allocate Lua state";
        return;
    }
    luaL_openlibs(lua_);
    // Sandbox: strip file/system access and dynamic code loading from the class env.
    removeGlobal(lua_, "os");
    removeGlobal(lua_, "io");
    removeGlobal(lua_, "package");
    removeGlobal(lua_, "load");
    removeGlobal(lua_, "loadfile");
    removeGlobal(lua_, "dofile");
    removeGlobal(lua_, "require");
    removeGlobal(lua_, "debug");

    // ctx table: reused for every dispatch; emit_event routes through the bridge.
    lua_newtable(lua_);
    lua_pushlightuserdata(lua_, &bridge_);
    lua_pushcclosure(lua_, luaBridgeEmitEvent, 1);
    lua_setfield(lua_, -2, "emit_event");
    lua_pushlightuserdata(lua_, &bridge_);
    lua_pushcclosure(lua_, luaBridgePrint, 1);
    lua_setglobal(lua_, "print");
    lua_pushinteger(lua_, 0); lua_setfield(lua_, -2, "self");
    lua_pushinteger(lua_, 0); lua_setfield(lua_, -2, "other");
    lua_pushnumber(lua_, 0.0); lua_setfield(lua_, -2, "dt");
    lua_pushboolean(lua_, 0); lua_setfield(lua_, -2, "is_fixed");
    contextTableRef_ = luaL_ref(lua_, LUA_REGISTRYINDEX);
}

LuaRuntime::~LuaRuntime() {
    if (lua_ != nullptr) {
        for (const auto& [handle, instance] : instances_)
            if (instance.tableRef != LUA_NOREF) luaL_unref(lua_, LUA_REGISTRYINDEX, instance.tableRef);
        for (auto& [guid, klass] : classes_)
            if (klass.tableRef != LUA_NOREF) luaL_unref(lua_, LUA_REGISTRYINDEX, klass.tableRef);
        if (contextTableRef_ != LUA_NOREF) luaL_unref(lua_, LUA_REGISTRYINDEX, contextTableRef_);
        lua_close(lua_);
    }
}

bool LuaRuntime::loadClassChunk(const assetfmt::Guid& classGuid, const char* loaderTag,
                                const std::function<bool()>& loadAndExecute, std::string* error) {
    if (lua_ == nullptr) {
        if (error) *error = "Lua runtime has no state";
        return false;
    }
    if (!loadAndExecute()) {
        if (error) *error = std::string(loaderTag) + " failed: " + lastError_;
        return false;
    }
    if (!lua_istable(lua_, -1)) {
        lua_pop(lua_, 1);
        if (error) *error = std::string(loaderTag) + " must return the class table";
        return false;
    }
    ClassState* klass = nullptr;
    const auto existing = classes_.find(classGuid);
    if (existing == classes_.end()) {
        ClassState fresh;
        fresh.classGuid = classGuid;
        klass = &classes_.emplace(classGuid, std::move(fresh)).first->second;
    } else {
        klass = &existing->second;
        ++klass->revision;
    }
    if (klass->tableRef != LUA_NOREF) luaL_unref(lua_, LUA_REGISTRYINDEX, klass->tableRef);
    klass->tableRef = luaL_ref(lua_, LUA_REGISTRYINDEX);
    rebuildInstances(classGuid);
    return true;
}

bool LuaRuntime::loadClassSource(const assetfmt::Guid& classGuid, std::string_view source, std::string* error) {
    return loadClassChunk(classGuid, "class compile", [this, &source]() {
        if (luaL_loadbuffer(lua_, source.data(), source.size(), "class") != LUA_OK ||
            lua_pcall(lua_, 0, 1, 0) != LUA_OK) {
            lastError_ = lua_tostring(lua_, -1) != nullptr ? lua_tostring(lua_, -1) : "unknown Lua error";
            lua_pop(lua_, 1);
            return false;
        }
        return true;
    }, error);
}

bool LuaRuntime::loadClassBytecode(const assetfmt::Guid& classGuid, std::span<const std::byte> bytecode,
                                   std::string* error) {
    if (bytecode.empty()) {
        if (error) *error = ".elua bytecode is empty";
        return false;
    }
    return loadClassChunk(classGuid, ".elua load", [this, &bytecode]() {
        if (luaL_loadbufferx(lua_, reinterpret_cast<const char*>(bytecode.data()), bytecode.size(), "elua", "b") != LUA_OK ||
            lua_pcall(lua_, 0, 1, 0) != LUA_OK) {
            lastError_ = lua_tostring(lua_, -1) != nullptr ? lua_tostring(lua_, -1) : "unknown Lua error";
            lua_pop(lua_, 1);
            return false;
        }
        return true;
    }, error);
}

bool LuaRuntime::loadClassFileIfChanged(const assetfmt::Guid& classGuid, const std::filesystem::path& file,
                                        std::string* error) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        if (error) *error = "Lua class file not found: " + core::pathToUtf8(file);
        return false;
    }
    const auto written = std::filesystem::last_write_time(file, ec);
    const auto size = std::filesystem::file_size(file, ec);
    const auto existing = classes_.find(classGuid);
    if (existing != classes_.end() && existing->second.written == written &&
        existing->second.sourceSize == size) {
        return true; // unchanged since the last load
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open Lua class file: " + core::pathToUtf8(file);
        return false;
    }
    std::string source{std::istreambuf_iterator<char>(in), {}};
    if (!loadClassSource(classGuid, source, error)) return false;
    auto& klass = classes_.at(classGuid);
    klass.written = written;
    klass.sourceSize = size;
    return true;
}

bool LuaRuntime::hasClass(const assetfmt::Guid& classGuid) const noexcept {
    return classes_.find(classGuid) != classes_.end();
}

std::size_t LuaRuntime::classCount() const noexcept {
    return classes_.size();
}

std::size_t LuaRuntime::instanceCount() const noexcept {
    return instances_.size();
}

std::uint64_t LuaRuntime::classRevision(const assetfmt::Guid& classGuid) const noexcept {
    const auto it = classes_.find(classGuid);
    return it == classes_.end() ? 0 : it->second.revision;
}

bool LuaRuntime::pushInstanceValue(const ScriptValue& value, std::string* error) {
    switch (value.type) {
        case ScriptPropertyType::Float: lua_pushnumber(lua_, static_cast<lua_Number>(value.floatValue)); break;
        case ScriptPropertyType::Int: lua_pushinteger(lua_, static_cast<lua_Integer>(value.intValue)); break;
        case ScriptPropertyType::Bool: lua_pushboolean(lua_, value.boolValue ? 1 : 0); break;
        case ScriptPropertyType::Vec2:
        case ScriptPropertyType::Vec3: {
            const core::Vec3 v = value.type == ScriptPropertyType::Vec2
                ? core::Vec3(value.vec2Value.x, value.vec2Value.y, 0.0f) : value.vec3Value;
            lua_createtable(lua_, 0, 3);
            lua_pushnumber(lua_, static_cast<lua_Number>(v.x)); lua_setfield(lua_, -2, "x");
            lua_pushnumber(lua_, static_cast<lua_Number>(v.y)); lua_setfield(lua_, -2, "y");
            lua_pushnumber(lua_, static_cast<lua_Number>(v.z)); lua_setfield(lua_, -2, "z");
            break;
        }
        case ScriptPropertyType::EntityGuid:
            lua_pushinteger(lua_, static_cast<lua_Integer>(value.intValue));
            break;
        case ScriptPropertyType::AssetGuid: {
            const auto text = value.guidValue.toString();
            lua_pushlstring(lua_, text.data(), text.size());
            break;
        }
    }
    if (error) error->clear();
    return true;
}

bool LuaRuntime::pullInstanceValue(const Instance& instance, const std::string& fieldName,
                                   ScriptPropertyType type, ScriptValue& out, std::string* error) const {
    lua_rawgeti(lua_, LUA_REGISTRYINDEX, instance.tableRef);
    lua_getfield(lua_, -1, fieldName.c_str());
    const int valueType = lua_type(lua_, -1);
    bool ok = false;
    switch (type) {
        case ScriptPropertyType::Float:
            if (valueType == LUA_TNUMBER) { out = ScriptValue::makeFloat(static_cast<float>(lua_tonumber(lua_, -1))); ok = true; }
            break;
        case ScriptPropertyType::Int:
            if (valueType == LUA_TNUMBER && lua_isinteger(lua_, -1)) { out = ScriptValue::makeInt(lua_tointeger(lua_, -1)); ok = true; }
            break;
        case ScriptPropertyType::Bool:
            if (valueType == LUA_TBOOLEAN) { out = ScriptValue::makeBool(lua_toboolean(lua_, -1) != 0); ok = true; }
            break;
        case ScriptPropertyType::Vec2:
        case ScriptPropertyType::Vec3: {
            core::Vec3 v{};
            if (valueType == LUA_TTABLE) {
                bool hasX = false, hasY = false, hasZ = false;
                lua_getfield(lua_, -1, "x");
                if (lua_type(lua_, -1) == LUA_TNUMBER) { v.x = static_cast<float>(lua_tonumber(lua_, -1)); hasX = true; }
                lua_pop(lua_, 1);
                lua_getfield(lua_, -1, "y");
                if (lua_type(lua_, -1) == LUA_TNUMBER) { v.y = static_cast<float>(lua_tonumber(lua_, -1)); hasY = true; }
                lua_pop(lua_, 1);
                lua_getfield(lua_, -1, "z");
                if (lua_type(lua_, -1) == LUA_TNUMBER) { v.z = static_cast<float>(lua_tonumber(lua_, -1)); hasZ = true; }
                lua_pop(lua_, 1);
                ok = hasX && hasY && hasZ;
            }
            if (ok) out = type == ScriptPropertyType::Vec2 ? ScriptValue::makeVec2({v.x, v.y}) : ScriptValue::makeVec3(v);
            break;
        }
        case ScriptPropertyType::EntityGuid:
            if (valueType == LUA_TNUMBER && lua_isinteger(lua_, -1)) {
                ScriptValue value;
                value.type = ScriptPropertyType::EntityGuid;
                value.intValue = lua_tointeger(lua_, -1);
                out = value;
                ok = true;
            }
            break;
        case ScriptPropertyType::AssetGuid:
            if (valueType == LUA_TSTRING) {
                assetfmt::Guid guid;
                if (assetfmt::Guid::parseUuid(lua_tostring(lua_, -1), guid)) {
                    out = ScriptValue::makeAssetGuid(guid);
                    ok = true;
                }
            }
            break;
    }
    lua_pop(lua_, 2); // value + instance table
    if (!ok && error) *error = "instance field '" + fieldName + "' does not match type " + toString(type);
    return ok;
}

void LuaRuntime::rebuildInstances(const assetfmt::Guid& classGuid) {
    // A reloaded class table replaces every live instance table of that class; all
    // instance fields (SerializeField overrides and runtime state) are carried over
    // so hot reload keeps gameplay state.
    for (auto& [handle, instance] : instances_) {
        if (instance.classGuid != classGuid) continue;
        const auto klass = classes_.find(classGuid);
        if (klass == classes_.end()) continue;
        // Copy every field of the old instance table, then rebind the metatable.
        lua_rawgeti(lua_, LUA_REGISTRYINDEX, instance.tableRef); // stack: [old]
        const int oldIndex = lua_gettop(lua_);
        lua_newtable(lua_); // stack: [old, next]
        const int nextIndex = lua_gettop(lua_);
        lua_pushnil(lua_); // first key; stack: [old, next, nil]
        while (lua_next(lua_, oldIndex) != 0) { // stack: [old, next, key, value]
            lua_pushvalue(lua_, -2); // stack: [old, next, key, value, key]
            lua_insert(lua_, -2); // stack: [old, next, key, key, value]
            lua_settable(lua_, nextIndex); // next[key] = value; stack: [old, next, key]
        }
        lua_rawgeti(lua_, LUA_REGISTRYINDEX, klass->second.tableRef); // stack: [old, next, class]
        lua_setmetatable(lua_, nextIndex); // stack: [old, next]
        lua_pop(lua_, 1); // drop old; stack: [next]
        luaL_unref(lua_, LUA_REGISTRYINDEX, instance.tableRef);
        instance.tableRef = luaL_ref(lua_, LUA_REGISTRYINDEX); // pops next
    }
}

std::uint64_t LuaRuntime::createInstance(const assetfmt::Guid& classGuid, const ScriptComponentData& data,
                                         std::uint64_t entityId, std::string* error) {
    const auto klass = classes_.find(classGuid);
    if (klass == classes_.end() || lua_ == nullptr) {
        if (error) *error = "Lua class " + classGuid.toString() + " is not loaded";
        return 0;
    }
    lua_rawgeti(lua_, LUA_REGISTRYINDEX, klass->second.tableRef);
    lua_newtable(lua_); // instance table
    lua_pushvalue(lua_, -2);
    lua_setmetatable(lua_, -2); // class as metatable → SerializeField defaults
    lua_remove(lua_, -2); // drop the class table
    for (const auto& [name, value] : data.properties) {
        if (!pushInstanceValue(value, error)) {
            lua_pop(lua_, 1); // instance table
            return 0;
        }
        lua_setfield(lua_, -2, name.c_str());
    }
    Instance instance;
    instance.handle = nextHandle_++;
    instance.classGuid = classGuid;
    instance.entityId = entityId;
    instance.tableRef = luaL_ref(lua_, LUA_REGISTRYINDEX);
    const auto handle = instance.handle;
    instances_.emplace(handle, std::move(instance));
    return handle;
}

void LuaRuntime::destroyInstance(std::uint64_t handle) noexcept {
    const auto it = instances_.find(handle);
    if (it == instances_.end()) return;
    if (it->second.tableRef != LUA_NOREF) luaL_unref(lua_, LUA_REGISTRYINDEX, it->second.tableRef);
    instances_.erase(it);
}

bool LuaRuntime::hasInstance(std::uint64_t handle) const noexcept {
    return instances_.find(handle) != instances_.end();
}

bool LuaRuntime::instanceActive(std::uint64_t handle) const noexcept {
    const auto it = instances_.find(handle);
    return it != instances_.end() && it->second.active;
}

std::uint32_t LuaRuntime::instanceErrorCount(std::uint64_t handle) const noexcept {
    const auto it = instances_.find(handle);
    return it == instances_.end() ? 0 : it->second.errors;
}

bool LuaRuntime::captureInstanceProperties(std::uint64_t handle, ScriptComponentData& data,
                                           std::string* error) const {
    const auto it = instances_.find(handle);
    if (it == instances_.end()) {
        if (error) *error = "unknown Lua script instance";
        return false;
    }
    if (registry_ == nullptr) {
        if (error) *error = "property capture requires a ScriptBindingRegistry";
        return false;
    }
    const auto klass = registry_->find(it->second.classGuid);
    if (!klass) {
        if (error) *error = "script class is not registered";
        return false;
    }
    auto chain = registry_->baseChain(it->second.classGuid);
    data.classGuid = it->second.classGuid;
    data.backend = ScriptBackend::Lua;
    data.properties.clear();
    for (const auto& ancestor : chain)
        for (const auto& field : ancestor->serializeFields) {
            ScriptValue value;
            if (!pullInstanceValue(it->second, field.name, field.type, value, error)) return false;
            data.properties.emplace_back(field.name, value);
        }
    return true;
}

void LuaRuntime::recordInstanceError(Instance& instance, const char* hookName) {
    ++instance.errors;
    lastError_ = std::string(hookName) + ": " +
        (lua_tostring(lua_, -1) != nullptr ? lua_tostring(lua_, -1) : "unknown Lua error");
    lua_pop(lua_, 1);
    if (logSink_) logSink_("script error [class " + instance.classGuid.toString() + "]: " + lastError_);
    if (instance.errors >= config_.maxErrorsPerInstance) {
        instance.active = false;
        if (logSink_) logSink_("script instance disabled after exceeding the error budget");
    }
}

void LuaRuntime::dispatch(std::uint64_t handle, const char* hookName, bool passDeltaSeconds, bool passOther,
                          const ScriptContext& ctx) {
    const auto instanceIt = instances_.find(handle);
    if (instanceIt == instances_.end() || !instanceIt->second.active || lua_ == nullptr) return;
    auto& instance = instanceIt->second;
    const auto klass = classes_.find(instance.classGuid);
    if (klass == classes_.end()) return;
    lua_rawgeti(lua_, LUA_REGISTRYINDEX, klass->second.tableRef); // stack: class
    const int classIndex = lua_gettop(lua_);
    lua_getfield(lua_, -1, hookName); // stack: class, fn
    if (!lua_isfunction(lua_, -1)) {
        lua_pop(lua_, 2);
        return;
    }
    lua_rawgeti(lua_, LUA_REGISTRYINDEX, instance.tableRef); // stack: class, fn, self
    lua_rawgeti(lua_, LUA_REGISTRYINDEX, contextTableRef_); // stack: class, fn, self, ctx
    lua_pushinteger(lua_, static_cast<lua_Integer>(ctx.self.value));
    lua_setfield(lua_, -2, "self");
    lua_pushinteger(lua_, static_cast<lua_Integer>(ctx.other.value));
    lua_setfield(lua_, -2, "other");
    lua_pushnumber(lua_, ctx.deltaSeconds);
    lua_setfield(lua_, -2, "dt");
    lua_pushboolean(lua_, passDeltaSeconds ? 1 : 0);
    lua_setfield(lua_, -2, "is_fixed");
    if (passDeltaSeconds) lua_pushnumber(lua_, ctx.deltaSeconds);
    if (passOther) lua_pushinteger(lua_, static_cast<lua_Integer>(ctx.other.value));
    lua_remove(lua_, classIndex); // drop the class table → fn, self, ctx[, dt][, other]
    bridge_.user = ctx.hostUser;
    bridge_.emit = ctx.hostEmitEvent;
    // Lua method calls take the implicit self: fn(self, ctx[, dt|other])
    const int args = 2 + (passDeltaSeconds ? 1 : 0) + (passOther ? 1 : 0);
    if (lua_pcall(lua_, args, 0, 0) != LUA_OK) recordInstanceError(instance, hookName);
    bridge_.emit = nullptr;
    bridge_.user = nullptr;
}

void LuaRuntime::onInit(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, "on_init", false, false, ctx); }
void LuaRuntime::onTick(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, "on_tick", true, false, ctx); }
void LuaRuntime::onFixedTick(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, "on_fixed_tick", true, false, ctx); }
void LuaRuntime::onCollisionEnter(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, "on_collision_enter", false, true, ctx); }
void LuaRuntime::onDestroy(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, "on_destroy", false, false, ctx); }

std::uint64_t LuaRuntime::runGcFrameBudget() {
    if (lua_ == nullptr) return 0;
    const auto begin = std::chrono::steady_clock::now();
    std::uint64_t steps = 0;
    for (;;) {
        const auto elapsedMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        if (elapsedMs >= config_.gcBudgetMs || steps >= 64) break;
        lua_gc(lua_, LUA_GCSTEP, 1);
        ++steps;
    }
    gcSteps_ += steps;
    return steps;
}

bool compileLuaBytecode(std::string_view source, std::vector<std::byte>& out, std::string* error) {
    lua_State* L = luaL_newstate();
    if (L == nullptr) {
        if (error) *error = "cannot allocate Lua state for bytecode compilation";
        return false;
    }
    struct WriterContext {
        std::vector<std::byte>* out;
    } writerContext{&out};
    bool ok = false;
    if (luaL_loadbuffer(L, source.data(), source.size(), "elua") == LUA_OK) {
        const auto writer = [](lua_State*, const void* block, std::size_t size, void* userData) -> int {
            const auto* context = static_cast<WriterContext*>(userData);
            const auto* bytes = static_cast<const std::byte*>(block);
            context->out->insert(context->out->end(), bytes, bytes + size);
            return 0;
        };
        out.clear();
        ok = lua_dump(L, writer, &writerContext, 1 /*strip*/) == 0;
        if (!ok) {
            if (error) *error = "Lua bytecode dump failed";
            out.clear();
        }
    } else {
        if (error) *error = lua_tostring(L, -1) != nullptr ? lua_tostring(L, -1) : "Lua compile failed";
    }
    lua_close(L);
    return ok;
}

} // namespace irrcry::scripting

#endif // IRRCRY_HAVE_LUA
