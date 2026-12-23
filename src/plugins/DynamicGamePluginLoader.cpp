#include "plugins/DynamicGamePluginLoader.h"

#include "core/Utf8Path.h"

#include <algorithm>
#include <exception>
#include <system_error>
#include <utility>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

namespace irrcry::plugins {
namespace fs = std::filesystem;
namespace {

struct Module final {
    void* handle{};
    fs::path path;
    ~Module() {
        if (!handle) return;
#ifdef _WIN32
        (void)FreeLibrary(reinterpret_cast<HMODULE>(handle));
#else
        (void)dlclose(handle);
#endif
        handle = nullptr;
    }
};

void setDiagnostic(PluginLoadDiagnostic* diagnostic, std::string message) {
    if (diagnostic) diagnostic->message = std::move(message);
}

std::string systemError() {
#ifdef _WIN32
    return "Win32 error " + std::to_string(GetLastError());
#else
    const char* message = dlerror();
    return message ? std::string(message) : std::string("unknown dynamic-loader error");
#endif
}

std::shared_ptr<Module> openModule(const fs::path& path, std::string* error) {
    auto module = std::make_shared<Module>();
    module->path = path;
#ifdef _WIN32
    module->handle = reinterpret_cast<void*>(LoadLibraryExW(
        path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
#else
    dlerror();
    module->handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
    if (!module->handle) {
        if (error) *error = "cannot load game plugin module '" + core::pathToUtf8(path) + "': " + systemError();
        return {};
    }
    return module;
}

void* symbol(const std::shared_ptr<Module>& module, const char* name) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(module->handle), name));
#else
    dlerror();
    return dlsym(module->handle, name);
#endif
}


PluginLoadingPhase loadingPhaseFromString(std::string_view value) {
    if (value == "PreConfig") return PluginLoadingPhase::PreConfig;
    if (value == "PostConfig") return PluginLoadingPhase::PostConfig;
    if (value == "PostEngine") return PluginLoadingPhase::PostEngine;
    if (value == "Editor") return PluginLoadingPhase::Editor;
    if (value == "OnDemand") return PluginLoadingPhase::OnDemand;
    return PluginLoadingPhase::Core;
}

bool isInside(const fs::path& root, const fs::path& candidate) {
    auto r = root.begin();
    auto c = candidate.begin();
    for (; r != root.end(); ++r, ++c) if (c == candidate.end() || *r != *c) return false;
    return true;
}

} // namespace

DynamicGamePluginLoader::DynamicGamePluginLoader(std::string expectedAbiHash)
    : expectedAbiHash_(std::move(expectedAbiHash)) {
    if (expectedAbiHash_.empty()) {
#ifdef IRRCRY_PLUGIN_ABI_HASH
        expectedAbiHash_ = IRRCRY_PLUGIN_ABI_HASH;
#endif
    }
}

bool DynamicGamePluginLoader::load(const fs::path& manifestFile, LoadedGamePlugin& output,
                                   PluginLoadDiagnostic* diagnostic) const {
    if (diagnostic) diagnostic->message.clear();
    if (expectedAbiHash_.size() != 64) {
        setDiagnostic(diagnostic, "the host plugin ABI hash is not configured (expected 64 hexadecimal characters)");
        return false;
    }

    PluginManifest manifest;
    ManifestDiagnostic manifestDiagnostic;
    // A game runtime may ship no editorModule DLL/SO, so validate the manifest
    // first and then validate the selected gameModule path below.
    if (!loadManifest(manifestFile, manifest, &manifestDiagnostic, expectedAbiHash_, false)) {
        setDiagnostic(diagnostic, "plugin manifest rejected: " + manifestDiagnostic.message);
        return false;
    }
    if (manifest.type == "Editor") {
        setDiagnostic(diagnostic, "editor-only plugin cannot be loaded by the game runtime: " + manifest.id);
        return false;
    }
    if (!manifest.hasGameModule()) {
        setDiagnostic(diagnostic, "plugin manifest does not declare gameModule: " + manifest.id);
        return false;
    }

    std::error_code ec;
    const fs::path packageRoot = fs::weakly_canonical(manifestFile.parent_path(), ec);
    if (ec) {
        setDiagnostic(diagnostic, "cannot resolve plugin package root: " + ec.message());
        return false;
    }
    const fs::path modulePath = fs::weakly_canonical(packageRoot / core::pathFromUtf8(manifest.gameModule), ec);
    if (ec || !fs::is_regular_file(modulePath, ec) || !isInside(packageRoot, modulePath)) {
        setDiagnostic(diagnostic, "game module is missing or resolves outside its plugin package: " + manifest.gameModule);
        return false;
    }

    std::string moduleError;
    auto module = openModule(modulePath, &moduleError);
    if (!module) {
        setDiagnostic(diagnostic, std::move(moduleError));
        return false;
    }

    const auto abiFn = reinterpret_cast<IrrCryGamePluginAbiVersionFn>(symbol(module, IRRCRY_GAME_PLUGIN_ABI_SYMBOL));
    const auto hashFn = reinterpret_cast<IrrCryGamePluginAbiHashFn>(symbol(module, IRRCRY_GAME_PLUGIN_HASH_SYMBOL));
    const auto createFn = reinterpret_cast<IrrCryCreateGamePluginFn>(symbol(module, IRRCRY_GAME_PLUGIN_CREATE_SYMBOL));
    const auto destroyFn = reinterpret_cast<IrrCryDestroyGamePluginFn>(symbol(module, IRRCRY_GAME_PLUGIN_DESTROY_SYMBOL));
    if (!abiFn || !hashFn || !createFn || !destroyFn) {
        setDiagnostic(diagnostic, "game plugin is missing one or more required ABI exports (ABI version/hash/create/destroy)");
        return false;
    }

    std::uint32_t moduleAbi{};
    const char* moduleHash{};
    try {
        moduleAbi = abiFn();
        moduleHash = hashFn();
    } catch (...) {
        setDiagnostic(diagnostic, "game plugin ABI query threw an exception");
        return false;
    }
    if (moduleAbi != kIrrCryGamePluginModuleAbi) {
        setDiagnostic(diagnostic, "game plugin module ABI version mismatch: expected " +
            std::to_string(kIrrCryGamePluginModuleAbi) + ", got " + std::to_string(moduleAbi));
        return false;
    }
    if (!moduleHash || expectedAbiHash_ != moduleHash || manifest.abiHash != moduleHash) {
        setDiagnostic(diagnostic, "game plugin exported ABI hash does not match the host and .eplugin manifest");
        return false;
    }

    EngineGamePlugin* raw = nullptr;
    try { raw = createFn(); }
    catch (...) {
        setDiagnostic(diagnostic, "game plugin factory threw an exception");
        return false;
    }
    if (!raw) {
        setDiagnostic(diagnostic, "game plugin factory returned null");
        return false;
    }

    std::string instanceId;
    std::string instanceVersion;
    try {
        instanceId = raw->id();
        instanceVersion = raw->version();
    } catch (...) {
        destroyFn(raw);
        setDiagnostic(diagnostic, "game plugin identity query threw an exception");
        return false;
    }
    if (instanceId != manifest.id || instanceVersion != manifest.version) {
        destroyFn(raw);
        setDiagnostic(diagnostic, "game plugin factory identity/version does not match the .eplugin manifest");
        return false;
    }

    // Capturing module in the deleter guarantees destroyFn and the object's
    // virtual destructor execute before the operating system unmaps plugin code.
    std::shared_ptr<EngineGamePlugin> instance(raw, [module, destroyFn](EngineGamePlugin* plugin) noexcept {
        if (plugin) destroyFn(plugin);
    });
    output.manifest = std::move(manifest);
    output.manifestPath = manifestFile;
    output.modulePath = modulePath;
    output.instance = std::move(instance);
    return true;
}

bool DynamicGamePluginLoader::loadAndRegister(const fs::path& manifestFile,
                                               GamePluginManager& manager,
                                               PluginLoadDiagnostic* diagnostic) const {
    LoadedGamePlugin loaded;
    if (!load(manifestFile, loaded, diagnostic)) return false;
    std::string error;
    const auto phase = loadingPhaseFromString(loaded.manifest.loadingPhase);
    if (!manager.registerPlugin(std::move(loaded.instance), loaded.manifest.dependencies, &error, phase)) {
        setDiagnostic(diagnostic, "loaded game plugin could not be registered: " + error);
        return false;
    }
    return true;
}

bool DynamicGamePluginLoader::loadDirectory(const fs::path& directory,
                                             GamePluginManager& manager,
                                             std::vector<PluginLoadDiagnostic>* diagnostics) const {
    std::error_code ec;
    if (!fs::is_directory(directory, ec)) {
        if (ec == std::errc::no_such_file_or_directory || !fs::exists(directory)) return true;
        if (diagnostics) diagnostics->push_back({"plugin directory is not accessible: " + core::pathToUtf8(directory) + ": " + ec.message()});
        return false;
    }
    struct Candidate final { fs::path path; PluginManifest descriptor; int phase{}; };
    auto phaseOrder = [](std::string_view phase) {
        if (phase == "PreConfig") return 0;
        if (phase == "Core") return 1;
        if (phase == "PostConfig") return 2;
        if (phase == "PostEngine") return 3;
        if (phase == "Editor") return 4;
        return 5; // OnDemand
    };
    std::vector<Candidate> candidates;
    bool success = true;
    for (fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end;
         it != end; it.increment(ec)) {
        if (ec) { if (diagnostics) diagnostics->push_back({"plugin directory enumeration failed: " + ec.message()}); return false; }
        if (it->is_symlink(ec)) { if (it->is_directory(ec)) it.disable_recursion_pending(); continue; }
        if (it->is_regular_file(ec) && it->path().extension() == ".eplugin") {
            PluginManifest descriptor;
            ManifestDiagnostic descriptorError;
            if (!loadManifest(it->path(), descriptor, &descriptorError, expectedAbiHash_, false)) {
                success = false;
                if (diagnostics) diagnostics->push_back({core::pathToUtf8(it->path()) + ": plugin manifest rejected: " + descriptorError.message});
            } else {
                const int phase = phaseOrder(descriptor.loadingPhase);
                candidates.push_back({it->path(), std::move(descriptor), phase});
            }
        }
        if (ec) { if (diagnostics) diagnostics->push_back({"cannot inspect plugin entry: " + ec.message()}); return false; }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.phase != b.phase) return a.phase < b.phase;
        return core::genericPathToUtf8(a.path.filename()) < core::genericPathToUtf8(b.path.filename());
    });
    for (const auto& candidate : candidates) {
        if (candidate.descriptor.type == "Editor") continue; // Editor DLLs are loaded by the editor extension host.
        PluginLoadDiagnostic local;
        if (!loadAndRegister(candidate.path, manager, &local)) {
            success = false;
            if (diagnostics) diagnostics->push_back({core::pathToUtf8(candidate.path) + ": " + local.message});
        }
    }
    return success;
}

} // namespace irrcry::plugins
