#include "assets_format/EAsset.h"
#include "core/Json.h"
#include "core/Utf8Path.h"
#include "plugins/DynamicGamePluginLoader.h"
#include "plugins/PluginRuntime.h"
#include "../common/ToolArgs.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
std::string readText(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open " + irrcry::core::pathToUtf8(path));
    input.seekg(0, std::ios::end);
    const auto length = input.tellg();
    if (length < 0 || static_cast<std::uintmax_t>(length) > 16u * 1024u * 1024u)
        throw std::runtime_error("file is empty or exceeds 16 MiB: " + irrcry::core::pathToUtf8(path));
    input.seekg(0, std::ios::beg);
    std::string text(static_cast<std::size_t>(length), '\0');
    if (!text.empty()) input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (!input && !text.empty()) throw std::runtime_error("read failed: " + irrcry::core::pathToUtf8(path));
    return text;
}

bool isInside(const fs::path& root, const fs::path& candidate) {
    auto r = root.begin();
    auto c = candidate.begin();
    for (; r != root.end(); ++r, ++c) if (c == candidate.end() || *r != *c) return false;
    return true;
}

struct PluginDeclaration final {
    fs::path manifestPath;
    std::string id;
    std::string version;
};

std::vector<PluginDeclaration> declaredPluginManifests(const irrcry::core::json::Value& manifest,
                                                       const fs::path& distributionRoot) {
    std::vector<PluginDeclaration> result;
    const auto* plugins = manifest.get("gamePlugins");
    if (!plugins) return result; // Backward compatibility: old exports had no gamePlugins field.
    if (!plugins->isArray() || plugins->array().size() > 10'000)
        throw std::runtime_error("gamePlugins must be an array of at most 10000 entries");

    std::set<std::string> unique;
    for (const auto& entry : plugins->array()) {
        std::string relativeText;
        std::string expectedId;
        std::string expectedVersion;
        if (entry.isString()) {
            // Legacy schema: ["GamePlugins/id/plugin.eplugin"]
            relativeText = entry.string();
        } else if (entry.isObject()) {
            // Current exporter schema: [{"id":"...","version":"...","package":"..."}]
            if (!irrcry::core::json::asString(entry.get("package"), relativeText) ||
                !irrcry::core::json::asString(entry.get("id"), expectedId) || expectedId.empty() ||
                !irrcry::core::json::asString(entry.get("version"), expectedVersion) || expectedVersion.empty())
                throw std::runtime_error("gamePlugins object requires non-empty id/version and package fields");
        } else {
            throw std::runtime_error("gamePlugins entry must be a legacy path string or a package object");
        }
        if (relativeText.empty() || relativeText.size() > 4096)
            throw std::runtime_error("gamePlugins contains an invalid manifest path");
        const fs::path relative = irrcry::core::pathFromUtf8(relativeText);
        if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
            throw std::runtime_error("game plugin manifest path must be relative: " + relativeText);
        for (const auto& component : relative)
            if (component == "..") throw std::runtime_error("game plugin manifest path traversal rejected: " + relativeText);
        if (relative.extension() != ".eplugin")
            throw std::runtime_error("game plugin manifest must use the .eplugin extension: " + relativeText);

        std::error_code ec;
        const fs::path canonical = fs::weakly_canonical(distributionRoot / relative, ec);
        if (ec || !isInside(distributionRoot, canonical) || !fs::is_regular_file(canonical, ec))
            throw std::runtime_error("declared game plugin manifest is missing or outside the export: " + relativeText);
        const auto key = irrcry::core::genericPathToUtf8(canonical);
        if (!unique.insert(key).second)
            throw std::runtime_error("gamePlugins contains a duplicate manifest: " + relativeText);
        result.push_back({canonical, std::move(expectedId), std::move(expectedVersion)});
    }
    return result;
}

std::size_t loadAndInitializeGamePlugins(const irrcry::core::json::Value& manifest,
                                         const fs::path& distributionRoot,
                                         irrcry::plugins::GamePluginManager& manager) {
    irrcry::plugins::DynamicGamePluginLoader loader;
    const auto manifests = declaredPluginManifests(manifest, distributionRoot);
    for (const auto& declaration : manifests) {
        irrcry::plugins::LoadedGamePlugin loaded;
        irrcry::plugins::PluginLoadDiagnostic diagnostic;
        if (!loader.load(declaration.manifestPath, loaded, &diagnostic))
            throw std::runtime_error("game plugin rejected (" + irrcry::core::pathToUtf8(declaration.manifestPath) + "): " + diagnostic.message);
        if ((!declaration.id.empty() && loaded.manifest.id != declaration.id) ||
            (!declaration.version.empty() && loaded.manifest.version != declaration.version))
            throw std::runtime_error("game plugin manifest identity/version differs from game.export.json: " +
                                     irrcry::core::pathToUtf8(declaration.manifestPath));
        std::string registrationError;
        if (!manager.registerPlugin(loaded.instance, loaded.manifest.dependencies, &registrationError))
            throw std::runtime_error("game plugin registration failed (" + loaded.manifest.id + "): " + registrationError);
    }
    if (!manager.initializeAll()) {
        std::string details;
        for (const auto& status : manager.statuses()) {
            if (status.state != irrcry::plugins::PluginState::Active) {
                if (!details.empty()) details += "; ";
                details += status.id + ": " + status.error;
            }
        }
        manager.shutdownAll();
        throw std::runtime_error("game plugin initialization failed: " + details);
    }
    return manifests.size();
}

struct PluginShutdown final {
    irrcry::plugins::GamePluginManager& manager;
    ~PluginShutdown() { manager.shutdownAll(); }
};
} // namespace

int main(int argc, char** argv) {
    try {
        irrcry::tools::Utf8Arguments utf8Args(argc, argv);
        argc = utf8Args.argc();
        argv = utf8Args.argv();

        fs::path manifestPath;
        fs::path packagePath;
        std::size_t sceneBuildIndex = 0;
        bool sceneIndexExplicit = false;
        bool smoke = false;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--manifest" && i + 1 < argc)
                manifestPath = irrcry::tools::pathFromUtf8(argv[++i]);
            else if (argument == "--package" && i + 1 < argc)
                packagePath = irrcry::tools::pathFromUtf8(argv[++i]);
            else if (argument == "--scene-index" && i + 1 < argc) {
                const std::string raw=argv[++i]; std::size_t consumed=0;
                sceneBuildIndex=static_cast<std::size_t>(std::stoull(raw,&consumed));
                if(consumed!=raw.size()) throw std::runtime_error("--scene-index must be a non-negative integer");
                sceneIndexExplicit=true;
            }
            else if (argument == "--smoke-test") smoke = true;
            else if (argument == "--help") {
                std::cout << "IrrCryGameRuntime --manifest game.export.json [--package game.epak] [--scene-index N] [--smoke-test]\n";
                return 0;
            } else throw std::runtime_error("unknown argument: " + argument);
        }
        if (manifestPath.empty()) throw std::runtime_error("--manifest is required");

        std::error_code ec;
        const fs::path canonicalManifest = fs::weakly_canonical(fs::absolute(manifestPath), ec);
        if (ec || !fs::is_regular_file(canonicalManifest))
            throw std::runtime_error("export manifest does not exist: " + irrcry::core::pathToUtf8(manifestPath));
        const fs::path distributionRoot = fs::weakly_canonical(canonicalManifest.parent_path(), ec);
        if (ec) throw std::runtime_error("cannot resolve export directory: " + ec.message());

        const auto manifest = irrcry::core::json::Parser(readText(canonicalManifest)).parse();
        if (!manifest.isObject()) throw std::runtime_error("export manifest root must be a JSON object");
        std::string name;
        std::string scene;
        std::string pack;
        if (!irrcry::core::json::asString(manifest.get("name"), name) ||
            !irrcry::core::json::asString(manifest.get("start_scene"), scene))
            throw std::runtime_error("export manifest lacks name/start_scene");
        if(const auto* scenes=manifest.get("scenes")) {
            if(!scenes->isArray() || scenes->array().empty() || scenes->array().size()>100000)
                throw std::runtime_error("manifest scenes must be a non-empty array with at most 100000 entries");
            const irrcry::core::json::Value* selected = nullptr;
            std::size_t enabledIndex = 0;
            for(const auto& candidate : scenes->array()) {
                if(!candidate.isObject()) throw std::runtime_error("manifest scene entry must be an object");
                bool enabled=true;
                if(const auto* flag=candidate.get("enabled")) { if(!flag->isBool()) throw std::runtime_error("scene enabled flag must be boolean"); enabled=flag->boolean(); }
                if(!enabled) continue;
                const auto declaredIndex=candidate.get("buildIndex");
                std::uint32_t numericIndex{};
                if(declaredIndex && (!irrcry::core::json::asUInt(declaredIndex,numericIndex) || numericIndex!=enabledIndex))
                    throw std::runtime_error("enabled scene buildIndex does not match the enabled Build Settings order");
                if(enabledIndex==sceneBuildIndex) selected=&candidate;
                ++enabledIndex;
            }
            if(!selected) throw std::runtime_error("requested scene build index is out of range or disabled");
            std::string assetPath;
            if(!irrcry::core::json::asString(selected->get("asset"),assetPath) || assetPath.empty())
                throw std::runtime_error("enabled scene entry has no packaged asset path");
            scene=std::move(assetPath);
        } else if(sceneIndexExplicit && sceneBuildIndex!=0) {
            throw std::runtime_error("legacy export manifest only contains build scene index 0");
        }

        if (packagePath.empty()) {
            if (irrcry::core::json::asString(manifest.get("pack"), pack)) {
                const fs::path relative = irrcry::core::pathFromUtf8(pack);
                if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
                    throw std::runtime_error("manifest package path must be relative");
                for (const auto& component : relative)
                    if (component == "..") throw std::runtime_error("manifest package path traversal rejected");
                packagePath = distributionRoot / relative;
            } else packagePath = distributionRoot / "game.epak";
        } else if (packagePath.is_relative()) {
            packagePath = distributionRoot / packagePath;
        }
        const fs::path canonicalPackage = fs::weakly_canonical(packagePath, ec);
        if (ec || !isInside(distributionRoot, canonicalPackage) || !fs::is_regular_file(canonicalPackage))
            throw std::runtime_error("package path is missing or outside the export directory");

        irrcry::assetfmt::Epak epak;
        std::string error;
        if (!irrcry::assetfmt::readEpak(canonicalPackage, epak, &error))
            throw std::runtime_error("package validation failed: " + error);
        const auto* entry = epak.findPath(scene);
        if (!entry) throw std::runtime_error("start scene is absent from package index: " + scene);
        std::vector<std::byte> sceneBytes;
        if (!epak.read(*entry, sceneBytes, &error))
            throw std::runtime_error("start scene read failed: " + error);

        std::size_t verified = 0;
        for (const auto& assetEntry : epak.entries) {
            std::vector<std::byte> bytes;
            if (!epak.read(assetEntry, bytes, &error)) throw std::runtime_error(error);
            irrcry::assetfmt::Asset asset;
            if (!irrcry::assetfmt::readEAssetBytes(bytes, asset, &error))
                throw std::runtime_error("asset integrity failed for " + assetEntry.guid.toString() + ": " + error);
            for (const auto& dependency : asset.dependencies)
                if (!epak.find(dependency)) throw std::runtime_error("unresolved packaged dependency: " + dependency.toString());
            ++verified;
        }
        if (sceneBytes.size() < 4 || std::to_integer<char>(sceneBytes[0]) != 'E' ||
            std::to_integer<char>(sceneBytes[1]) != 'A' || std::to_integer<char>(sceneBytes[2]) != 'S' ||
            std::to_integer<char>(sceneBytes[3]) != 'T')
            throw std::runtime_error("start scene entry is not an EAsset container");

        irrcry::plugins::TypeRegistry pluginTypes;
        irrcry::plugins::GamePluginManager pluginManager(pluginTypes);
        PluginShutdown shutdown{pluginManager};
        const std::size_t pluginCount = loadAndInitializeGamePlugins(manifest, distributionRoot, pluginManager);
        std::cout << "Runtime package " << name << ": verified " << verified
                  << " assets; initialized " << pluginCount << " game plugins; build scene index "
                  << sceneBuildIndex << " (" << scene << ") loaded into the headless runtime validation layer.\n";
        if (!smoke)
            std::cout << "This binary is the headless export-validation runtime. A renderer-enabled game target is supplied by the engine build.\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "Runtime validation failed: " << exception.what() << "\n";
        return 1;
    }
}
