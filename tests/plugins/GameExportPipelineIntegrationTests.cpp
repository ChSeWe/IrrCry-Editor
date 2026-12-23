#include "core/Utf8Path.h"
#include "project/ProjectFile.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

namespace {
void writeText(const fs::path& path, const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
    output.flush();
    assert(output.good());
}

std::string readText(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

std::string quote(const fs::path& path) {
    std::string value = irrcry::core::pathToUtf8(path);
    std::string result = "\"";
    for (const char ch : value) {
        if (ch == '"') result += "\\\"";
        else result += ch;
    }
    result += '"';
    return result;
}
}

int main(int argc, char** argv) {
    assert(argc == 5);
    const fs::path exporter = irrcry::core::pathFromUtf8(argv[1]);
    const fs::path runtime = irrcry::core::pathFromUtf8(argv[2]);
    const fs::path pluginSource = irrcry::core::pathFromUtf8(argv[3]);
    const std::string abiHash = argv[4];
    assert(fs::is_regular_file(exporter));
    assert(fs::is_regular_file(runtime));
    assert(fs::is_regular_file(pluginSource));
    assert(abiHash.size() == 64);

    const fs::path root = fs::temp_directory_path() / "irrcry-game-export-pipeline-e2e";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);
    const fs::path projectRoot = root / "Project";
    const fs::path outputRoot = root / "Export";
    fs::create_directories(projectRoot / "Scenes");
    writeText(projectRoot / "Scenes" / "Main.scene",
              "<scene version=\"1\"><metadata name=\"export-pipeline-e2e\"/></scene>\n");
    writeText(projectRoot / "Scenes" / "Hub.scene",
              "<scene version=\"1\"><metadata name=\"export-pipeline-hub\"/></scene>\n");

    irrcry::project::Project project;
    project.projectId = irrcry::assetfmt::Guid("f1a148a1-3246-4f5a-b6ab-2d670d62c08c");
    project.name = "Export Pipeline Integration";
    project.version = "1.0.0";
    project.startScene = "Scenes/Main.scene";
    // Disabled Build Settings entries do not consume build indices, matching
    // Unity: Main=0, Hub=1 even though a disabled scene sits between them.
    project.scenes = {{"Scenes/Main.scene", true}, {"Scenes/Disabled.scene", false}, {"Scenes/Hub.scene", true}};
    project.assets.push_back({
        irrcry::assetfmt::Guid("b794f165-6f32-4e50-89a8-149f6de01c83"),
        "Scenes/Main.scene", irrcry::assetfmt::AssetType::Scene});
    project.assets.push_back({
        irrcry::assetfmt::Guid("7a87f01a-1e1b-4ace-b7f2-4c4a420b290a"),
        "Scenes/Hub.scene", irrcry::assetfmt::AssetType::Scene});
    std::string projectError;
    assert(irrcry::project::saveAtomic(projectRoot / "Game.eproj", project, &projectError));

    const fs::path pluginRoot = projectRoot / "Plugins" / "DynamicTest";
    fs::create_directories(pluginRoot);
    fs::copy_file(pluginSource, pluginRoot / pluginSource.filename(), fs::copy_options::overwrite_existing);
    writeText(pluginRoot / "Test.eplugin",
        "{\"schemaVersion\":1,\"id\":\"org.irrcry.tests.dynamic\",\"version\":\"1.2.3\","
        "\"abiHash\":\"" + abiHash + "\",\"capabilities\":[\"game\"],\"dependencies\":[],"
        "\"gameModule\":\"" + irrcry::core::pathToUtf8(pluginSource.filename()) + "\"}");

    const fs::path logFile = root / "exporter.log";
    const std::string command = quote(exporter) +
        " --project " + quote(projectRoot / "Game.eproj") +
        " --output " + quote(outputRoot) +
        " --runtime " + quote(runtime) +
        " --profile kepler --target kepler_gl33 > " + quote(logFile) + " 2>&1";
    const int exitCode = std::system(command.c_str());
    if (exitCode != 0) {
        std::cerr << "Game exporter integration command failed (system code " << exitCode << "):\n"
                  << readText(logFile) << "\nCommand: " << command << '\n';
    }
    assert(exitCode == 0);

    const fs::path pluginStepOutput = outputRoot / ".irrcry-pipeline" / "tests" / "plugin-build-step.txt";
    assert(fs::is_regular_file(pluginStepOutput));
    const auto marker = readText(pluginStepOutput);
    assert(marker.find("executed-by=org.irrcry.tests.dynamic") != std::string::npos);
    assert(marker.find("phase=Custom") != std::string::npos);

    const fs::path exportedManifest = outputRoot / "game.export.json";
    assert(fs::is_regular_file(exportedManifest));
    const auto manifestText = readText(exportedManifest);
    assert(manifestText.find("\"gamePlugins\"") != std::string::npos);
    assert(manifestText.find("\"buildIndex\": 1") != std::string::npos);
    assert(manifestText.find("Scenes/Hub.scene") != std::string::npos);
    assert(manifestText.find("Scenes/Disabled.scene") != std::string::npos); // recorded, but with enabled=false and no asset.
    assert(manifestText.find("\"org.irrcry.tests.dynamic\"") != std::string::npos);
    assert(fs::is_regular_file(outputRoot / "game.epak"));
    assert(fs::is_regular_file(outputRoot / "game.zip"));
    assert(fs::is_regular_file(outputRoot / "SHA256SUMS.txt"));
    assert(fs::is_regular_file(outputRoot / "IrrCryGame") || fs::is_regular_file(outputRoot / "IrrCryGame.exe"));
    assert(fs::is_regular_file(outputRoot / "GamePlugins" / "org_irrcry_tests_dynamic" / "Test.eplugin"));
    assert(fs::is_regular_file(outputRoot / "GamePlugins" / "org_irrcry_tests_dynamic" / pluginSource.filename()));
    assert(fs::is_regular_file(projectRoot / ".irrcry" / "AssetRegistry.json"));
    const std::string sceneOneCommand = quote(runtime) + " --manifest " + quote(exportedManifest) +
        " --package " + quote(outputRoot / "game.epak") + " --scene-index 1 --smoke-test > " + quote(root / "scene-one.log") + " 2>&1";
    const int sceneOneExit = std::system(sceneOneCommand.c_str());
    if(sceneOneExit != 0) std::cerr << "Runtime scene index 1 failed:\n" << readText(root / "scene-one.log") << '\n';
    assert(sceneOneExit == 0);
    const std::string outOfRangeCommand = quote(runtime) + " --manifest " + quote(exportedManifest) +
        " --package " + quote(outputRoot / "game.epak") + " --scene-index 2 > " + quote(root / "scene-range.log") + " 2>&1";
    assert(std::system(outOfRangeCommand.c_str()) != 0);

    // Re-export without changing inputs. The custom plugin step's hidden
    // intermediate is preserved and must be served from the content-hash cache.
    const fs::path secondLog = root / "exporter-second.log";
    const std::string secondCommand = quote(exporter) +
        " --project " + quote(projectRoot / "Game.eproj") +
        " --output " + quote(outputRoot) +
        " --runtime " + quote(runtime) +
        " --profile kepler --target kepler_gl33 > " + quote(secondLog) + " 2>&1";
    const int secondExitCode = std::system(secondCommand.c_str());
    if (secondExitCode != 0)
        std::cerr << "Second game exporter integration command failed:\n" << readText(secondLog) << '\n';
    assert(secondExitCode == 0);
    const auto secondRunLog = readText(secondLog);
    assert(secondRunLog.find("[CACHE] Custom :: test.plugin.write-export-marker") != std::string::npos);

    std::cout << "GameExportPipelineIntegrationTests: PASS\n";
    fs::remove_all(root, ec);
    return 0;
}
