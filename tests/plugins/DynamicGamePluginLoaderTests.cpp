#include "plugins/DynamicGamePluginLoader.h"
#include "core/Utf8Path.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    assert(argc == 3);
    const fs::path moduleSource = irrcry::core::pathFromUtf8(argv[1]);
    const std::string abiHash = argv[2];
    assert(abiHash.size() == 64);
    const fs::path root = fs::temp_directory_path() / "irrcry-dynamic-game-plugin-test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    const fs::path module = root / moduleSource.filename();
    fs::copy_file(moduleSource, module, fs::copy_options::overwrite_existing);
    const fs::path manifest = root / "Test.eplugin";
    {
        std::ofstream out(manifest, std::ios::binary | std::ios::trunc);
        out << "{\"schemaVersion\":1,\"id\":\"org.irrcry.tests.dynamic\",\"version\":\"1.2.3\","
            << "\"abiHash\":\"" << abiHash << "\",\"capabilities\":[\"game\"],\"dependencies\":[],"
            << "\"gameModule\":\"" << module.filename().string() << "\"}";
        assert(out.good());
    }

    irrcry::plugins::TypeRegistry types;
    irrcry::build::BuildPipeline pipeline;
    irrcry::plugins::GamePluginManager manager(types, &pipeline);
    irrcry::plugins::DynamicGamePluginLoader loader(abiHash);
    irrcry::plugins::PluginLoadDiagnostic diagnostic;
    assert(loader.loadAndRegister(manifest, manager, &diagnostic));
    assert(diagnostic.message.empty());
    assert(manager.initializeAll());
    const auto statuses = manager.statuses();
    assert(statuses.size() == 1);
    assert(statuses.front().state == irrcry::plugins::PluginState::Active);
    manager.shutdownAll();
    const auto shutdownStatuses = manager.statuses();
    assert(shutdownStatuses.size() == 1);
    assert(shutdownStatuses.front().state != irrcry::plugins::PluginState::Active);

    // ABI mismatch must be rejected before the plugin is registered.
    irrcry::plugins::DynamicGamePluginLoader wrongAbi(std::string(64, '0'));
    irrcry::plugins::LoadedGamePlugin rejected;
    assert(!wrongAbi.load(manifest, rejected, &diagnostic));
    assert(!diagnostic.message.empty());

    fs::remove_all(root, ec);
    std::cout << "DynamicGamePluginLoaderTests: PASS\n";
    return 0;
}
