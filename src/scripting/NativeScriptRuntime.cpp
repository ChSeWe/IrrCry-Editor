#include "core/Utf8Path.h"
#include "scripting/NativeScriptRuntime.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

namespace irrcry::scripting {
namespace {

using AbiFn = std::uint32_t (*)();
using ClassesFn = const NativeScriptClassEntry* (*)(std::uint32_t*);

void* openModule(const fs::path& path) {
#ifdef _WIN32
    return reinterpret_cast<void*>(LoadLibraryW(path.c_str()));
#else
    return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

void closeModuleHandle(void* handle) noexcept {
#ifdef _WIN32
    if (handle != nullptr) FreeLibrary(reinterpret_cast<HMODULE>(handle));
#else
    if (handle != nullptr) dlclose(handle);
#endif
}

void* resolveSymbol(void* handle, const char* name) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(handle), name));
#else
    return dlsym(handle, name);
#endif
}

} // namespace

NativeScriptRuntime::NativeScriptRuntime(std::filesystem::path modulePath, StateSink stateSink, std::string* error)
    : modulePath_(std::move(modulePath)), stateSink_(std::move(stateSink)) {
    (void)reloadIfChanged(error, /*forceInitialLoad=*/true);
}

NativeScriptRuntime::~NativeScriptRuntime() {
    shutdown();
}

std::filesystem::path NativeScriptRuntime::stagedModulePath() const {
    // Private staging copies: the watched file may be rebuilt (or overwritten) in
    // place while a mapping of the previous build is still live, which would either
    // crash (POSIX: truncating a mapped file) or fail (Windows locks loaded DLLs).
    auto stagedName = modulePath_.stem();
    stagedName += core::pathFromUtf8("." + std::to_string(loadSerial_ + 1) + ".staged");
    stagedName += modulePath_.extension();
    return modulePath_.parent_path() / stagedName;
}

bool NativeScriptRuntime::loadModule(const fs::path& watchedPath, const fs::path& stagedPath,
                                      ModuleState& out, std::string* error) {
    std::error_code ec;
    out.handle = openModule(stagedPath);
    if (out.handle == nullptr) {
        if (error) *error = "cannot open GameScripts module: " + core::pathToUtf8(stagedPath);
        return false;
    }
    const auto abi = reinterpret_cast<AbiFn>(resolveSymbol(out.handle, "irrcry_script_module_abi"));
    const auto classes = reinterpret_cast<ClassesFn>(resolveSymbol(out.handle, "irrcry_script_module_classes"));
    if (abi == nullptr || classes == nullptr) {
        if (error) *error = "module does not export the IrrCry script ABI: " + core::pathToUtf8(stagedPath);
        closeModuleHandle(out.handle);
        out.handle = nullptr;
        return false;
    }
    if (abi() != kNativeScriptModuleAbi) {
        if (error) *error = "GameScripts module ABI mismatch: " + core::pathToUtf8(stagedPath);
        closeModuleHandle(out.handle);
        out.handle = nullptr;
        return false;
    }
    std::uint32_t count = 0;
    const auto* entries = classes(&count);
    if (entries == nullptr || count == 0) {
        if (error) *error = "GameScripts module exports no script classes: " + core::pathToUtf8(stagedPath);
        closeModuleHandle(out.handle);
        out.handle = nullptr;
        return false;
    }
    out.entries.assign(entries, entries + count);
    // Track the WATCHED file's stamp so the reload check is meaningful (the staged
    // copy's own mtime would never match the developer's build output).
    out.written = fs::last_write_time(watchedPath, ec);
    out.size = fs::file_size(watchedPath, ec);
    if (&out == &module_) {
        entryByGuid_.clear();
        for (std::size_t i = 0; i < module_.entries.size(); ++i)
            entryByGuid_.emplace(module_.entries[i].classGuid, i);
    }
    return true;
}

void NativeScriptRuntime::closeModule(ModuleState& module) noexcept {
    // Callers destroy their live instance objects through the module entries before
    // this; entryByGuid_ is owned by the caller's swap sequence, never cleared here.
    closeModuleHandle(module.handle);
    module.handle = nullptr;
    module.entries.clear();
}

void NativeScriptRuntime::shutdown() noexcept {
    for (auto& [handle, instance] : instances_) {
        if (instance.object == nullptr) continue;
        const auto it = entryByGuid_.find(instance.classGuid);
        if (it != entryByGuid_.end() && module_.entries[it->second].destroy != nullptr)
            module_.entries[it->second].destroy(instance.object);
        instance.object = nullptr;
    }
    instances_.clear();
    closeModuleHandle(module_.handle);
    module_ = {};
    entryByGuid_.clear();
    if (!activeModulePath_.empty()) {
        std::error_code ec;
        fs::remove(activeModulePath_, ec); // our private staging copy
    }
    activeModulePath_.clear();
}

bool NativeScriptRuntime::reloadIfChanged(std::string* error, bool forceInitialLoad) {
    std::error_code ec;
    if (!fs::exists(modulePath_, ec)) {
        if (forceInitialLoad && error && !valid())
            *error = "GameScripts module not found: " + core::pathToUtf8(modulePath_);
        return !forceInitialLoad; // nothing to swap to
    }
    const auto written = fs::last_write_time(modulePath_, ec);
    const auto size = fs::file_size(modulePath_, ec);
    if (!forceInitialLoad && valid() && module_.size == size && module_.written == written)
        return true; // unchanged

    // Capture live state through the OLD module before anything is torn down.
    struct Captured {
        std::uint64_t handle{};
        assetfmt::Guid classGuid{};
        std::uint64_t entityId{};
        std::vector<std::byte> state;
    };
    std::vector<Captured> captured;
    captured.reserve(instances_.size());
    for (auto& [handle, instance] : instances_) {
        const auto it = entryByGuid_.find(instance.classGuid);
        if (it == entryByGuid_.end()) continue;
        const auto& entry = module_.entries[it->second];
        if (entry.serializeState == nullptr) continue;
        const auto needed = entry.serializeState(instance.object, nullptr, 0);
        if (needed == 0) continue;
        Captured snapshot;
        snapshot.handle = handle;
        snapshot.classGuid = instance.classGuid;
        snapshot.entityId = instance.entityId;
        snapshot.state.resize(needed);
        if (entry.serializeState(instance.object, snapshot.state.data(), needed) != needed) continue;
        captured.push_back(std::move(snapshot));
    }

    // Stage a private copy of the new build and load it, so a broken output cannot
    // destroy the running module and in-place rebuilds never race a live mapping.
    const auto stagedPath = stagedModulePath();
    fs::copy_file(modulePath_, stagedPath, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        if (error) *error = "cannot stage the rebuilt GameScripts module: " + ec.message();
        return false;
    }
    auto removeStaged = [&stagedPath]() noexcept {
        std::error_code removeEc;
        fs::remove(stagedPath, removeEc);
    };

    ModuleState next;
    if (!loadModule(modulePath_, stagedPath, next, error)) {
        removeStaged();
        return false;
    }

    std::unordered_map<assetfmt::Guid, std::size_t, GuidHash> nextEntries;
    for (std::size_t i = 0; i < next.entries.size(); ++i) nextEntries.emplace(next.entries[i].classGuid, i);

    // Destroy the live objects through the OLD module, unload it, then recreate
    // every instance with the new module and restore the captured state.
    auto nextInstances = std::move(instances_);
    instances_.clear();
    for (auto& [handle, instance] : nextInstances) {
        const auto it = entryByGuid_.find(instance.classGuid);
        if (it == entryByGuid_.end()) continue;
        const auto& entry = module_.entries[it->second];
        if (entry.destroy != nullptr && instance.object != nullptr) entry.destroy(instance.object);
        instance.object = nullptr;
    }
    closeModule(module_);
    if (!activeModulePath_.empty()) {
        std::error_code removeEc;
        fs::remove(activeModulePath_, removeEc); // the previous staging copy is unmapped now
    }
    module_ = std::move(next);
    entryByGuid_ = std::move(nextEntries);
    activeModulePath_ = stagedPath;
    ++loadSerial_;

    for (auto& [handle, instance] : nextInstances) {
        const auto it = entryByGuid_.find(instance.classGuid);
        if (it == entryByGuid_.end()) continue; // class vanished in the new module build
        instance.object = module_.entries[it->second].create != nullptr ? module_.entries[it->second].create() : nullptr;
        instances_.emplace(handle, instance);
    }
    for (auto& snapshot : captured) {
        const auto instance = instances_.find(snapshot.handle);
        if (instance == instances_.end() || instance->second.object == nullptr) continue;
        const auto it = entryByGuid_.find(instance->second.classGuid);
        if (it == entryByGuid_.end()) continue;
        const auto& entry = module_.entries[it->second];
        if (entry.restoreState != nullptr)
            (void)entry.restoreState(instance->second.object, snapshot.state.data(),
                                     static_cast<std::uint32_t>(snapshot.state.size()));
        if (stateSink_)
            (void)stateSink_(snapshot.classGuid, snapshot.entityId, snapshot.state);
    }
    ++versionStamp_;
    return true;
}

std::uint64_t NativeScriptRuntime::createInstance(const assetfmt::Guid& classGuid, std::uint64_t entityId, std::string* error) {
    const auto it = entryByGuid_.find(classGuid);
    if (it == entryByGuid_.end() || module_.entries[it->second].create == nullptr) {
        if (error) *error = "GameScripts module has no class " + classGuid.toString();
        return 0;
    }
    Instance instance;
    instance.handle = nextHandle_++;
    instance.classGuid = classGuid;
    instance.entityId = entityId;
    instance.object = module_.entries[it->second].create();
    if (instance.object == nullptr) {
        if (error) *error = "script instance allocation failed";
        return 0;
    }
    const auto handle = instance.handle;
    instances_.emplace(handle, std::move(instance));
    return handle;
}

void NativeScriptRuntime::destroyInstance(std::uint64_t handle) noexcept {
    const auto it = instances_.find(handle);
    if (it == instances_.end()) return;
    const auto entry = entryByGuid_.find(it->second.classGuid);
    if (entry != entryByGuid_.end() && module_.entries[entry->second].destroy != nullptr && it->second.object != nullptr)
        module_.entries[entry->second].destroy(it->second.object);
    instances_.erase(it);
}

bool NativeScriptRuntime::hasInstance(std::uint64_t handle) const noexcept {
    const auto it = instances_.find(handle);
    return it != instances_.end() && it->second.object != nullptr;
}

bool NativeScriptRuntime::hasClass(const assetfmt::Guid& classGuid) const noexcept {
    return entryByGuid_.find(classGuid) != entryByGuid_.end();
}

void NativeScriptRuntime::dispatch(std::uint64_t handle, const ScriptContext& ctx, HookField hook) {
    const auto instance = instances_.find(handle);
    if (instance == instances_.end() || instance->second.object == nullptr) return;
    const auto entry = entryByGuid_.find(instance->second.classGuid);
    if (entry == entryByGuid_.end()) return;
    const auto fn = module_.entries[entry->second].*hook;
    if (fn != nullptr) fn(instance->second.object, &ctx);
}

void NativeScriptRuntime::onInit(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, ctx, &NativeScriptClassEntry::onInit); }
void NativeScriptRuntime::onTick(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, ctx, &NativeScriptClassEntry::onTick); }
void NativeScriptRuntime::onFixedTick(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, ctx, &NativeScriptClassEntry::onFixedTick); }
void NativeScriptRuntime::onCollisionEnter(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, ctx, &NativeScriptClassEntry::onCollisionEnter); }
void NativeScriptRuntime::onDestroy(std::uint64_t handle, const ScriptContext& ctx) { dispatch(handle, ctx, &NativeScriptClassEntry::onDestroy); }

bool NativeScriptRuntime::invokeCustomFunction(std::uint64_t handle, const ScriptContext& ctx,
                                               const char* functionName,
                                               std::span<const ScriptValue> arguments) noexcept {
    if (functionName == nullptr) return false;
    const auto instance = instances_.find(handle);
    if (instance == instances_.end() || instance->second.object == nullptr) return false;
    const auto entry = entryByGuid_.find(instance->second.classGuid);
    if (entry == entryByGuid_.end()) return false;
    const auto invoke = module_.entries[entry->second].invokeCustomFunction;
    if (invoke == nullptr) return false;
    return invoke(instance->second.object, &ctx, functionName, arguments.data(), arguments.size());
}

} // namespace irrcry::scripting
