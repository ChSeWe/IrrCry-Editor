#include "plugins/GamePluginModuleApi.h"
#include "build/BuildPipeline.h"

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <memory>
#include <vector>
#include <string>
#include <stdexcept>

namespace {
class TestPluginBuildStep final : public irrcry::build::IBuildStep {
public:
    std::string id() const override { return "test.plugin.write-export-marker"; }
    std::string version() const override { return "1"; }
    std::string ownerId() const override { return "org.irrcry.tests.dynamic"; }
    irrcry::build::BuildPhase phase() const noexcept override { return irrcry::build::BuildPhase::Custom; }
    std::vector<std::filesystem::path> outputs(const irrcry::build::BuildContext&) const override {
        return {".irrcry-pipeline/tests/plugin-build-step.txt"};
    }
    irrcry::build::StepExecution execute(const irrcry::build::BuildContext& context) override {
        irrcry::build::StepExecution result;
        try {
            const auto destination = context.buildRoot / ".irrcry-pipeline/tests/plugin-build-step.txt";
            std::filesystem::create_directories(destination.parent_path());
            std::ofstream output(destination, std::ios::binary | std::ios::trunc);
            output << "executed-by=org.irrcry.tests.dynamic\nphase=Custom\n";
            output.flush();
            if (!output) throw std::runtime_error("cannot write plugin build-step marker");
        } catch (const std::exception& exception) {
            result.success = false;
            result.diagnostics.push_back({irrcry::build::DiagnosticSeverity::Error,
                                          id(), exception.what(), {}, 0, 0});
        }
        return result;
    }
};

class TestGamePlugin final : public irrcry::plugins::EngineGamePlugin {
public:
    std::string id() const override { return "org.irrcry.tests.dynamic"; }
    std::string version() const override { return "1.2.3"; }
    void onRegisterBuildSteps(irrcry::build::BuildPipeline& pipeline) override {
        std::string error;
        if (!pipeline.addStep(std::make_shared<TestPluginBuildStep>(), &error))
            throw std::runtime_error("cannot register test plugin build step: " + error);
    }
    void onInitialize(irrcry::plugins::PluginContext&) override {
        initialized = true;
        if (const char* marker = std::getenv("IRRCRY_TEST_PLUGIN_MARKER")) {
            std::ofstream output(marker, std::ios::binary | std::ios::trunc);
            output << "initialized\n";
        }
    }
    void onShutdown() override {
        initialized = false;
        if (const char* marker = std::getenv("IRRCRY_TEST_PLUGIN_MARKER")) {
            std::ofstream output(marker, std::ios::binary | std::ios::app);
            output << "shutdown\n";
        }
    }
    static std::atomic_bool initialized;
};
std::atomic_bool TestGamePlugin::initialized{false};
}

extern "C" IRRCRY_GAME_PLUGIN_EXPORT std::uint32_t irrcryGamePluginAbiVersion() noexcept {
    return kIrrCryGamePluginModuleAbi;
}
extern "C" IRRCRY_GAME_PLUGIN_EXPORT const char* irrcryGamePluginAbiHash() noexcept {
    return IRRCRY_PLUGIN_ABI_HASH;
}
extern "C" IRRCRY_GAME_PLUGIN_EXPORT irrcry::plugins::EngineGamePlugin* irrcryCreateGamePlugin() noexcept {
    try { return new TestGamePlugin(); } catch (...) { return nullptr; }
}
extern "C" IRRCRY_GAME_PLUGIN_EXPORT void irrcryDestroyGamePlugin(irrcry::plugins::EngineGamePlugin* plugin) noexcept {
    delete plugin;
}
