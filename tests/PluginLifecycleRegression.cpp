#include "core/PluginSystem.h"

#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

using namespace irrcry::core;

struct TestPlugin final : IEditorPlugin {
    std::string id;
    std::vector<std::string>& log;
    bool failInitialize{};
    TestPlugin(std::string name, std::vector<std::string>& values, bool fail=false)
        : id(std::move(name)), log(values), failInitialize(fail) {}
    std::string name() const override { return id; }
    std::string version() const override { return "1.0"; }
    void onInitialize() override { log.push_back("init:" + id); if (failInitialize) throw std::runtime_error("intentional failure"); }
    void onShutdown() override { log.push_back("stop:" + id); }
};

int main() {
    auto& manager = PluginManager::instance();
    std::vector<std::string> log;
    auto dependent = std::make_shared<TestPlugin>("Dependent", log);
    auto base = std::make_shared<TestPlugin>("Base", log);
    assert(manager.registerPlugin(dependent, {"Base"}));
    assert(manager.registerPlugin(base));
    assert(!manager.unregisterPlugin("Base")); // registered dependents keep their dependency record intact
    manager.initializeAll();
    assert(manager.isPluginActive("Base") && manager.isPluginActive("Dependent"));
    assert(log.size() == 2 && log[0] == "init:Base" && log[1] == "init:Dependent");
    assert(!manager.setPluginEnabled("Base", false)); // active dependency cannot be disabled
    assert(manager.setPluginEnabled("Dependent", false));
    assert(manager.setPluginEnabled("Base", false));
    assert(!manager.isPluginActive("Base") && !manager.isPluginEnabled("Base"));
    assert(manager.setPluginEnabled("Base", true));
    assert(manager.setPluginEnabled("Dependent", true));
    assert(manager.isPluginActive("Dependent"));
    manager.shutdownAll();
    assert(!manager.isPluginActive("Base") && !manager.isPluginActive("Dependent"));
    assert(manager.unregisterPlugin("Dependent"));
    assert(manager.unregisterPlugin("Base"));

    auto broken = std::make_shared<TestPlugin>("Broken", log, true);
    auto healthy = std::make_shared<TestPlugin>("Healthy", log);
    assert(manager.registerPlugin(broken));
    assert(manager.registerPlugin(healthy));
    manager.initializeAll(); // one throwing plugin must not block later plugins
    assert(!manager.isPluginActive("Broken") && manager.isPluginActive("Healthy"));
    const auto states = manager.statuses();
    assert(states.size() == 2);
    manager.shutdownAll();
    assert(manager.unregisterPlugin("Broken"));
    assert(manager.unregisterPlugin("Healthy"));
    return 0;
}
