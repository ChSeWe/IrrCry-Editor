#include "assets_format/EAsset.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#ifndef IRRCRY_HLOD_BAKER_PATH
#error IRRCRY_HLOD_BAKER_PATH must identify the built HLOD baker executable
#endif

namespace fs = std::filesystem;
using namespace irrcry::assetfmt;

namespace {
std::string quote(const fs::path& path) {
    std::string s = path.string();
    std::string out = "\"";
    for (char c : s) { if (c == '\"') out += "\\\""; else out += c; }
    out += "\"";
    return out;
}
std::string textChunk(const Asset& asset, std::uint32_t id) {
    for (const auto& c : asset.chunks) if (c.id == id)
        return {reinterpret_cast<const char*>(c.bytes.data()), c.bytes.size()};
    return {};
}
}

int main() {
    const auto root = fs::temp_directory_path() / "irrcry_hlod_baker_test";
    std::error_code ec; fs::remove_all(root, ec); fs::create_directories(root);
    const auto obj = root / "tree.obj"; const auto mtl = root / "tree.mtl";
    const auto proxyPath = root / "tree_hlod.easset"; const auto atlasPath = root / "tree_atlas.easset";
    {
        std::ofstream f(mtl); f << "newmtl bark\nKd 0.35 0.22 0.12\nnewmtl leaves\nKd 0.1 0.55 0.2\n";
    }
    {
        std::ofstream f(obj);
        f << "mtllib tree.mtl\n"
             "v -1 0 0\nv 1 0 0\nv 0 3 0\nv 0 0 1\n"
             "vt 0 0\nvt 1 0\nvt 0.5 1\n"
             "usemtl bark\nf 1/1 2/2 3/3\n"
             "usemtl leaves\nf 1/1 3/3 4/2\n";
    }
    const fs::path baker = IRRCRY_HLOD_BAKER_PATH;
    const std::string command = quote(baker) + " --output " + quote(proxyPath) +
        " --atlas-output " + quote(atlasPath) + " --tile-size 64 --input " + quote(obj);
    const int result = std::system(command.c_str());
    assert(result == 0);
    assert(fs::exists(proxyPath) && fs::exists(atlasPath));

    Asset proxy, atlas; std::string error;
    assert(readEAsset(proxyPath, proxy, &error));
    assert(readEAsset(atlasPath, atlas, &error));
    assert(proxy.type == AssetType::Mesh && atlas.type == AssetType::Texture);
    assert(proxy.dependencies.size() == 1 && proxy.dependencies.front() == atlas.guid);
    const auto meshText = textChunk(proxy, ChunkData);
    const auto imposterText = textChunk(proxy, fourCC('I','M','P','T'));
    assert(meshText.find("vt ") != std::string::npos && meshText.find("f ") != std::string::npos);
    assert(imposterText.find("vt ") != std::string::npos && imposterText.find("imposter_0") != std::string::npos);
    const auto* image = [&]() -> const Chunk* {
        for (const auto& c : atlas.chunks) if (c.id == ChunkData) return &c;
        return nullptr;
    }();
    assert(image && image->bytes.size() > 64);
    const bool png = image->bytes.size() >= 8 && image->bytes[0] == std::byte{0x89} &&
        image->bytes[1] == std::byte{'P'} && image->bytes[2] == std::byte{'N'} && image->bytes[3] == std::byte{'G'};
    const bool bmp = image->bytes.size() >= 2 && image->bytes[0] == std::byte{'B'} && image->bytes[1] == std::byte{'M'};
    assert(png || bmp);
    fs::remove_all(root, ec);
    std::cout << "HLOD baker atlas/UV integration test passed\n";
    return 0;
}
