#include "assets_format/EAsset.h"
#include "core/Utf8Path.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static void writeText(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
    assert(output.good());
}

static std::string readText(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

int main(int argc, char** argv) {
    assert(argc == 4);
    const fs::path runtime = irrcry::core::pathFromUtf8(argv[1]);
    const fs::path moduleSource = irrcry::core::pathFromUtf8(argv[2]);
    const std::string abiHash = argv[3];
    assert(fs::is_regular_file(runtime));
    assert(fs::is_regular_file(moduleSource));
    assert(abiHash.size() == 64);

    const fs::path root = fs::temp_directory_path() / "irrcry-game-runtime-plugin-integration";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "GamePlugins" / "dynamic-test");
    fs::copy_file(moduleSource, root / "GamePlugins" / "dynamic-test" / moduleSource.filename(),
                  fs::copy_options::overwrite_existing);
    writeText(root / "GamePlugins" / "dynamic-test" / "Test.eplugin",
        "{\"schemaVersion\":1,\"id\":\"org.irrcry.tests.dynamic\",\"version\":\"1.2.3\","
        "\"abiHash\":\"" + abiHash + "\",\"capabilities\":[\"game\"],\"dependencies\":[],"
        "\"gameModule\":\"" + moduleSource.filename().string() + "\"}");

    irrcry::assetfmt::Asset scene;
    scene.guid = irrcry::assetfmt::Guid("8d6bc8b1-5471-4bc7-a129-7a8b7f5a85d1");
    scene.type = irrcry::assetfmt::AssetType::Scene;
    irrcry::assetfmt::Chunk meta;
    meta.id = irrcry::assetfmt::ChunkMeta;
    const std::string metadata = "runtime-plugin-integration-scene";
    meta.bytes.resize(metadata.size());
    for (std::size_t i = 0; i < metadata.size(); ++i) meta.bytes[i] = static_cast<std::byte>(metadata[i]);
    scene.chunks.push_back(std::move(meta));
    irrcry::assetfmt::Chunk data;
    data.id = irrcry::assetfmt::ChunkData;
    data.bytes = {std::byte{'S'}, std::byte{'C'}, std::byte{'N'}, std::byte{'E'}};
    scene.chunks.push_back(std::move(data));
    const fs::path sceneFile = root / "scene.easset";
    std::string error;
    assert(irrcry::assetfmt::writeEAsset(sceneFile, scene, &error));
    std::ifstream sceneInput(sceneFile, std::ios::binary);
    std::vector<std::byte> sceneBytes;
    for (char value; sceneInput.get(value);) sceneBytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(value)));
    irrcry::assetfmt::EpakSource source{scene.guid, "assets/Main.scene", std::move(sceneBytes), 0};
    assert(irrcry::assetfmt::writeEpak(root / "game.epak", std::span<const irrcry::assetfmt::EpakSource>(&source, 1), &error));

    writeText(root / "game.export.json",
        "{\"formatVersion\":1,\"name\":\"Runtime Plugin Integration\","
        "\"start_scene\":\"assets/Main.scene\",\"pack\":\"game.epak\","
        "\"gamePlugins\":[\"GamePlugins/dynamic-test/Test.eplugin\"]}");

    const fs::path marker = root / "plugin-lifecycle.txt";
#ifdef _WIN32
    _putenv_s("IRRCRY_TEST_PLUGIN_MARKER", irrcry::core::pathToUtf8(marker).c_str());
#else
    setenv("IRRCRY_TEST_PLUGIN_MARKER", irrcry::core::pathToUtf8(marker).c_str(), 1);
#endif
    const std::string command = "\"" + irrcry::core::pathToUtf8(runtime) + "\" --manifest \"" +
        irrcry::core::pathToUtf8(root / "game.export.json") + "\" --smoke-test";
    const int exitCode = std::system(command.c_str());
#ifdef _WIN32
    _putenv_s("IRRCRY_TEST_PLUGIN_MARKER", "");
#else
    unsetenv("IRRCRY_TEST_PLUGIN_MARKER");
#endif
    assert(exitCode == 0);
    assert(readText(marker) == "initialized\nshutdown\n");

    fs::remove_all(root, ec);
    std::cout << "GameRuntimePluginIntegrationTests: PASS\n";
    return 0;
}
