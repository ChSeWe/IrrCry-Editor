#include "plugins/PluginManifest.h"
#include "plugins/PluginRuntime.h"

#include <cassert>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;
using namespace irrcry::plugins;

namespace {
constexpr const char* kAbiHash = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

struct OwnedBuildStep final : irrcry::build::IBuildStep {
    std::string pluginId;
    std::string name;
    std::string id() const override { return pluginId + ":" + name; }
    std::string ownerId() const override { return pluginId; }
    irrcry::build::BuildPhase phase() const noexcept override { return irrcry::build::BuildPhase::Custom; }
    irrcry::build::StepExecution execute(const irrcry::build::BuildContext&) override { return {}; }
};

struct TestGamePlugin final : EngineGamePlugin {
    std::string pluginId;
    std::string pluginVersion;
    std::vector<std::string>& log;
    std::uint32_t typeVersion;
    bool failInit{};

    TestGamePlugin(std::string id, std::string version, std::vector<std::string>& events,
                   std::uint32_t typeVer, bool fail = false)
        : pluginId(std::move(id)), pluginVersion(std::move(version)), log(events),
          typeVersion(typeVer), failInit(fail) {}

    std::string id() const override { return pluginId; }
    std::string version() const override { return pluginVersion; }
    void onLoad(PluginContext&) override { log.push_back("load:" + pluginVersion); }
    void onRegisterTypes(TypeRegistry& registry) override {
        std::string error;
        const bool ok = registry.registerType(pluginId,
            {pluginId + ".component", "Sample Component", typeVersion, "layout-v" + std::to_string(typeVersion)}, &error);
        if (!ok) throw std::runtime_error(error);
        log.push_back("types:" + pluginVersion);
    }
    void onRegisterBuildSteps(irrcry::build::BuildPipeline& pipeline) override {
        auto step = std::make_shared<OwnedBuildStep>();
        step->pluginId = pluginId;
        step->name = "cook";
        std::string error;
        if (!pipeline.addStep(step, &error)) throw std::runtime_error(error);
    }
    void onInitialize(PluginContext&) override {
        log.push_back("init:" + pluginVersion);
        if (failInit) throw std::runtime_error("intentional plugin init failure");
    }
    void onHotReloadBegin() override { log.push_back("reload-begin:" + pluginVersion); }
    void onHotReloadEnd() override { log.push_back("reload-end:" + pluginVersion); }
    void onShutdown() override { log.push_back("shutdown:" + pluginVersion); }
};
}

int main() {
    PluginManifest manifest;
    ManifestDiagnostic diagnostic;
    const std::string valid = std::string(R"({
        "schemaVersion": 1,
        "id": "org.example.world-tools",
        "version": "1.2.0",
        "abiHash": ")") + kAbiHash + R"(",
        "type": "EditorRuntime",
        "loadingPhase": "PostEngine",
        "capabilities": ["editor.dock", "asset.importer"],
        "dependencies": ["org.example.base"],
        "editorModule": "bin/WorldTools.dll",
        "gameModule": "bin/WorldToolsGame.dll"
    })";
    assert(parseManifest(valid, manifest, &diagnostic, kAbiHash));
    assert(manifest.id == "org.example.world-tools");
    assert(manifest.hasEditorModule() && manifest.hasGameModule());
    assert(manifest.type == "EditorRuntime" && manifest.loadingPhase == "PostEngine");
    assert(manifest.capabilities.size() == 2 && manifest.dependencies.size() == 1);
    assert(!parseManifest(valid, manifest, &diagnostic, "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"));
    assert(diagnostic.message.find("ABI hash mismatch") != std::string::npos);

    auto traversal = valid;
    const auto location = traversal.find("bin/WorldToolsGame.dll");
    assert(location != std::string::npos);
    traversal.replace(location, std::string("bin/WorldToolsGame.dll").size(), "../evil.dll");
    assert(!parseManifest(traversal, manifest, &diagnostic));
    assert(diagnostic.message.find("safe relative") != std::string::npos);

    const auto root = fs::temp_directory_path() / "irrcry-plugin-manifest-regression";
    fs::remove_all(root);
    fs::create_directories(root / "bin");
    { std::ofstream(root / "bin/WorldTools.dll") << "fake-module"; }
    { std::ofstream(root / "bin/WorldToolsGame.dll") << "fake-game-module"; }
    { std::ofstream(root / "plugin.eplugin") << valid; }
    assert(loadManifest(root / "plugin.eplugin", manifest, &diagnostic, kAbiHash, true));
    fs::remove(root / "bin/WorldToolsGame.dll");
    assert(!loadManifest(root / "plugin.eplugin", manifest, &diagnostic, kAbiHash, true));
    assert(diagnostic.message.find("does not exist") != std::string::npos);
    fs::remove_all(root);

    irrcry::build::BuildPipeline buildPipeline;
    TypeRegistry types;
    GamePluginManager manager(types, &buildPipeline);
    std::vector<std::string> log;
    auto pluginV1 = std::make_shared<TestGamePlugin>("org.example.game", "1.0", log, 1);
    auto dependent = std::make_shared<TestGamePlugin>("org.example.dependent", "1.0", log, 2);
    assert(manager.registerPlugin(dependent, {"org.example.game"}));
    assert(manager.registerPlugin(pluginV1));
    assert(manager.initializeAll());
    assert(types.find("org.example.game.component").has_value());
    assert(types.find("org.example.game.component")->version == 1);
    assert(buildPipeline.orderedStepIds().size() == 2);

    // Registering into a live manager is transactional if initialization fails.
    auto failedRegistration = std::make_shared<TestGamePlugin>("org.example.bad", "1.0", log, 1, true);
    std::string registrationError;
    assert(!manager.registerPlugin(failedRegistration, {}, &registrationError));
    assert(!registrationError.empty());
    assert(!manager.unregisterPlugin("org.example.bad")); // failed registration was removed
    assert(!types.find("org.example.bad.component").has_value());
    assert(buildPipeline.orderedStepIds().size() == 2);

    std::string reloadError;
    auto pluginV2 = std::make_shared<TestGamePlugin>("org.example.game", "2.0", log, 2);
    assert(manager.hotReload("org.example.game", pluginV2, &reloadError));
    assert(types.find("org.example.game.component")->version == 2);
    assert(buildPipeline.orderedStepIds().size() == 2); // stale v1 build step was replaced

    auto broken = std::make_shared<TestGamePlugin>("org.example.game", "3.0", log, 3, true);
    assert(!manager.hotReload("org.example.game", broken, &reloadError));
    assert(types.find("org.example.game.component")->version == 2); // failed reload rolled back
    assert(buildPipeline.orderedStepIds().size() == 2);

    assert(!manager.setEnabled("org.example.game", false)); // active dependent prevents disabling
    assert(manager.setEnabled("org.example.dependent", false));
    assert(manager.setEnabled("org.example.game", false));
    assert(!types.find("org.example.game.component").has_value());
    assert(buildPipeline.orderedStepIds().empty());
    manager.shutdownAll();
    assert(manager.unregisterPlugin("org.example.dependent"));
    assert(manager.unregisterPlugin("org.example.game"));

    // Loading phases initialize deterministically; OnDemand remains registered
    // but dormant until explicitly enabled by the host or project.
    TypeRegistry phaseTypes;
    GamePluginManager phased(phaseTypes);
    std::vector<std::string> phaseLog;
    auto postEngine = std::make_shared<TestGamePlugin>("org.example.postengine", "post", phaseLog, 1);
    auto core = std::make_shared<TestGamePlugin>("org.example.core", "core", phaseLog, 1);
    auto onDemand = std::make_shared<TestGamePlugin>("org.example.ondemand", "ondemand", phaseLog, 1);
    assert(phased.registerPlugin(postEngine, {}, nullptr, PluginLoadingPhase::PostEngine));
    assert(phased.registerPlugin(onDemand, {}, nullptr, PluginLoadingPhase::OnDemand));
    assert(phased.registerPlugin(core, {}, nullptr, PluginLoadingPhase::Core));
    assert(phased.initializeAll());
    assert(phaseLog.size() == 6); // load/types/init for Core and PostEngine
    assert(phaseLog.front().find("core") != std::string::npos);
    assert(std::none_of(phaseLog.begin(), phaseLog.end(), [](const std::string& entry) {
        return entry.find("ondemand") != std::string::npos;
    }));
    assert(phased.setEnabled("org.example.ondemand", true));
    assert(std::any_of(phaseLog.begin(), phaseLog.end(), [](const std::string& entry) {
        return entry.find("ondemand") != std::string::npos;
    }));
    phased.shutdownAll();
    return 0;
}
