#include "assets_format/EAsset.h"
#include "../common/ToolArgs.h"
#if defined(IRRCRY_HAVE_MATERIAL_PIPELINE) && IRRCRY_HAVE_MATERIAL_PIPELINE
#include "material/MaterialGraph.h"
#endif

#include <filesystem>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace irrcry::assetfmt;

namespace {
std::vector<std::byte> readBytes(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open " + irrcry::tools::pathToUtf8(path));
    const std::string source((std::istreambuf_iterator<char>(file)), {});
    std::vector<std::byte> result(source.size());
    if (!source.empty()) std::memcpy(result.data(), source.data(), source.size());
    return result;
}

std::string readText(const fs::path& path) {
    const auto data = readBytes(path);
    std::string result(data.size(), '\0');
    if (!data.empty()) std::memcpy(result.data(), data.data(), data.size());
    return result;
}

void writeBytes(const fs::path& path, const std::vector<std::byte>& data) {
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) throw std::runtime_error("cannot write " + irrcry::tools::pathToUtf8(path));
    file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!file) throw std::runtime_error("write failed: " + irrcry::tools::pathToUtf8(path));
}

AssetType assetTypeFromString(const std::string& value) {
    if (value == "mesh") return AssetType::Mesh;
    if (value == "texture") return AssetType::Texture;
    if (value == "material") return AssetType::Material;
    if (value == "materialinstance") return AssetType::MaterialInstance;
    if (value == "shader") return AssetType::Shader;
    if (value == "audio") return AssetType::Audio;
    if (value == "scene") return AssetType::Scene;
    if (value == "graph") return AssetType::Graph;
    if (value == "input") return AssetType::InputActions;
    if (value == "ui") return AssetType::UILayout;
    if (value == "prefab") return AssetType::Prefab;
    if (value == "animation") return AssetType::Animation;
    if (value == "font") return AssetType::Font;
    return AssetType::RawFile;
}

void appendChunk(Asset& asset, std::uint32_t id, const std::vector<std::byte>& data,
                 std::uint8_t alignment = 16) {
    Chunk chunk;
    chunk.id = id;
    chunk.alignment = alignment;
    chunk.bytes = data;
    asset.chunks.push_back(std::move(chunk));
}

void createAsset(int argc, char** argv) {
    if (argc < 5) {
        std::cerr << "create <input> <output.easset> <type> [guid] [import-settings.json]\n";
        throw std::runtime_error("not enough arguments for create");
    }

    const fs::path inputPath = irrcry::tools::pathFromUtf8(argv[2]);
    Asset asset;
    asset.type = assetTypeFromString(argv[4]);
    asset.guid = argc > 5 ? Guid(argv[5]) : Guid("asset:" + irrcry::tools::genericPathToUtf8(inputPath));
    if (asset.guid.isZero()) throw std::runtime_error("asset GUID must not be zero");

    std::vector<std::byte> payload;
    if (asset.type == AssetType::MaterialInstance) {
#if defined(IRRCRY_HAVE_MATERIAL_PIPELINE) && IRRCRY_HAVE_MATERIAL_PIPELINE
        const std::string source = readText(inputPath);
        irrcry::material::Instance instance;
        std::string parseError;
        if (!irrcry::material::parseInstanceJson(source, instance, &parseError)) {
            throw std::runtime_error(".ematinst validation failed: " + parseError);
        }
        asset.dependencies.push_back(instance.parent);
        const std::string canonicalJson = irrcry::material::serializeInstanceJson(instance);
        payload.resize(canonicalJson.size());
        if (!canonicalJson.empty()) std::memcpy(payload.data(), canonicalJson.data(), canonicalJson.size());
#else
        throw std::runtime_error("material instance cooking requires the material pipeline at build time");
#endif
    } else {
        payload = readBytes(inputPath);
    }
    appendChunk(asset, ChunkData, payload);

    if (argc > 6) {
        const auto metadata = readBytes(irrcry::tools::pathFromUtf8(argv[6]));
        if (metadata.size() > 4u * 1024u * 1024u) {
            throw std::runtime_error("import profile exceeds 4 MiB");
        }
        appendChunk(asset, ChunkMeta, metadata, 4);
    }

    std::string error;
    if (!writeEAsset(irrcry::tools::pathFromUtf8(argv[3]), asset, &error)) throw std::runtime_error(error);
    std::cout << "Created " << irrcry::tools::pathToUtf8(irrcry::tools::pathFromUtf8(argv[3])) << " guid=" << asset.guid.toString()
              << " dependencies=" << asset.dependencies.size() << "\n";
}

void inspectAsset(const fs::path& path) {
    std::string error;
    if (path.extension() == ".epak") {
        Epak archive;
        if (!readEpak(path, archive, &error)) throw std::runtime_error(error);
        std::cout << "EPAK v1 entries=" << archive.entries.size() << "\n";
        for (const auto& entry : archive.entries) {
            std::cout << entry.guid.toString() << " pathHash=" << std::hex << entry.pathHash64
                      << std::dec << " size=" << entry.size << " offset=" << entry.offset << "\n";
        }
        return;
    }

    Asset asset;
    if (!readEAsset(path, asset, &error)) throw std::runtime_error(error);
    std::cout << "EAsset v" << asset.version << " type=" << static_cast<unsigned>(asset.type)
              << " guid=" << asset.guid.toString() << " chunks=" << asset.chunks.size()
              << " dependencies=" << asset.dependencies.size() << "\n";
    for (const auto& chunk : asset.chunks) {
        std::cout << "  chunk=" << std::hex << chunk.id << std::dec
                  << " bytes=" << chunk.bytes.size()
                  << " alignment=" << unsigned(chunk.alignment) << "\n";
    }
    for (const auto& dependency : asset.dependencies) {
        std::cout << "  dependency=" << dependency.toString() << "\n";
    }
}

void packArchive(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "pack <output.epak> <path.easset>...\n";
        throw std::runtime_error("not enough arguments for pack");
    }
    std::vector<EpakSource> sources;
    for (int i = 3; i < argc; ++i) {
        Asset asset;
        std::string error;
        if (!readEAsset(irrcry::tools::pathFromUtf8(argv[i]), asset, &error)) {
            throw std::runtime_error(std::string(argv[i]) + ": " + error);
        }
        EpakSource source;
        source.guid = asset.guid;
        source.path = irrcry::tools::genericPathToUtf8(irrcry::tools::pathFromUtf8(argv[i]).filename());
        source.bytes = readBytes(irrcry::tools::pathFromUtf8(argv[i]));
        sources.push_back(std::move(source));
    }
    std::string error;
    if (!writeEpak(irrcry::tools::pathFromUtf8(argv[2]), sources, &error)) throw std::runtime_error(error);
    std::cout << "Packed " << sources.size() << " assets into " << irrcry::tools::pathToUtf8(irrcry::tools::pathFromUtf8(argv[2])) << "\n";
}

void listArchive(const fs::path& path) {
    Epak archive;
    std::string error;
    if (!readEpak(path, archive, &error)) throw std::runtime_error(error);
    for (const auto& entry : archive.entries) {
        std::cout << entry.guid.toString() << "  " << std::hex << entry.pathHash64
                  << std::dec << "  " << entry.size << " bytes\n";
    }
}

void extractArchive(int argc, char** argv) {
    if (argc < 5) {
        std::cerr << "extract <archive.epak> <guid|path:...> <output>\n";
        throw std::runtime_error("not enough arguments for extract");
    }
    Epak archive;
    std::string error;
    if (!readEpak(irrcry::tools::pathFromUtf8(argv[2]), archive, &error)) throw std::runtime_error(error);
    const std::string key = argv[3];
    const EpakEntry* entry = key.starts_with("path:")
        ? archive.findPath(key.substr(5)) : archive.find(Guid(key));
    if (entry == nullptr) throw std::runtime_error("entry not found");
    std::vector<std::byte> data;
    if (!archive.read(*entry, data, &error)) throw std::runtime_error(error);
    writeBytes(irrcry::tools::pathFromUtf8(argv[4]), data);
}
} // namespace

int main(int argc, char** argv) {
    irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
    try {
        if (argc < 2) {
            std::cerr << "irrcry-asset-pipeline create|inspect|verify|pack|list|extract ...\n";
            return 2;
        }
        const std::string command = argv[1];
        if (command == "create") {
            createAsset(argc, argv);
        } else if (command == "inspect" || command == "verify") {
            if (argc < 3) throw std::runtime_error("inspect/verify requires an input path");
            inspectAsset(irrcry::tools::pathFromUtf8(argv[2]));
        } else if (command == "pack") {
            packArchive(argc, argv);
        } else if (command == "list") {
            if (argc < 3) throw std::runtime_error("list requires an archive path");
            listArchive(irrcry::tools::pathFromUtf8(argv[2]));
        } else if (command == "extract") {
            extractArchive(argc, argv);
        } else {
            std::cerr << "unknown command: " << command << "\n";
            return 2;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "asset pipeline error: " << error.what() << "\n";
        return 1;
    }
}
