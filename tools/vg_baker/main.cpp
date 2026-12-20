#include "graphics/vgeom/VirtualGeometry.h"
#include "graphics/vgeom/MeshSimplifier.h"
#include "../common/ToolArgs.h"

#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace irrcry::graphics::vgeom;

bool parseObj(const std::filesystem::path& path, MeshInput& mesh) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string kind;
        row >> kind;
        if (kind == "v") {
            Vertex vertex;
            if (!(row >> vertex.position.x >> vertex.position.y >> vertex.position.z)) return false;
            mesh.vertices.push_back(vertex);
        } else if (kind == "f") {
            std::vector<std::uint32_t> face;
            std::string token;
            while (row >> token) {
                const auto slash = token.find('/');
                if (slash != std::string::npos) token.resize(slash);
                int index{};
                const auto [end, ec] = std::from_chars(token.data(), token.data() + token.size(), index);
                if (ec != std::errc{} || end != token.data() + token.size() || index == 0) return false;
                const int resolved = index > 0 ? index - 1 : static_cast<int>(mesh.vertices.size()) + index;
                if (resolved < 0 || static_cast<std::size_t>(resolved) >= mesh.vertices.size()) return false;
                face.push_back(static_cast<std::uint32_t>(resolved));
            }
            if (face.size() < 3) return false;
            for (std::size_t i = 1; i + 1 < face.size(); ++i)
                mesh.indices.insert(mesh.indices.end(), {face[0], face[i], face[i + 1]});
        }
    }
    return !mesh.vertices.empty() && !mesh.indices.empty();
}

bool parseText(const std::filesystem::path& path, MeshInput& mesh) {
    std::ifstream in(path);
    if (!in) return false;
    std::string kind;
    while (in >> kind) {
        if (kind == "v") {
            Vertex vertex;
            if (!(in >> vertex.position.x >> vertex.position.y >> vertex.position.z)) return false;
            mesh.vertices.push_back(vertex);
        } else if (kind == "f") {
            std::uint32_t a{}, b{}, c{};
            if (!(in >> a >> b >> c)) return false;
            mesh.indices.insert(mesh.indices.end(), {a, b, c});
        } else {
            std::string rest;
            std::getline(in, rest);
        }
    }
    return !mesh.vertices.empty() && !mesh.indices.empty();
}

bool parseFloat(std::string_view text, float& value) {
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    return ec == std::errc{} && end == text.data() + text.size() && std::isfinite(value);
}

bool parseRatios(std::string_view text, std::vector<float>& ratios) {
    ratios.clear();
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto item = text.substr(0, comma);
        float value{};
        if (!parseFloat(item, value) || value <= 0.0f || value >= 1.0f) return false;
        if (!ratios.empty() && value >= ratios.back()) return false;
        ratios.push_back(value);
        if (comma == std::string_view::npos) break;
        text.remove_prefix(comma + 1);
    }
    return !ratios.empty();
}

std::filesystem::path lodPath(const std::filesystem::path& base, std::size_t index) {
    auto filename = base.stem();
    filename += ".lod" + std::to_string(index);
    filename += base.extension();
    return base.parent_path() / filename;
}

void usage() {
    std::cerr << "Usage: irrcry-editor-vg-baker input.obj|input.mesh.txt output.easset "
                 "[--lod-ratios 0.5,0.25] [--max-error worldUnits] [--no-preserve-boundaries]\n";
}
}

int main(int argc, char** argv) {
    irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
    if (argc < 3) { usage(); return 2; }
    std::vector<float> lodRatios;
    QemOptions qemOptions;
    for (int i = 3; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--lod-ratios" && i + 1 < argc) {
            if (!parseRatios(argv[++i], lodRatios)) { std::cerr << "Invalid LOD ratios; use strictly descending values in (0,1).\n"; return 2; }
        } else if (arg == "--max-error" && i + 1 < argc) {
            if (!parseFloat(argv[++i], qemOptions.maxError) || qemOptions.maxError < 0.0f) { std::cerr << "Invalid --max-error value.\n"; return 2; }
        } else if (arg == "--no-preserve-boundaries") {
            qemOptions.preserveBoundaries = false;
        } else {
            usage(); return 2;
        }
    }

    MeshInput mesh;
    const std::filesystem::path inputPath = irrcry::tools::pathFromUtf8(argv[1]);
    const bool parsed = inputPath.extension() == ".obj" ? parseObj(inputPath, mesh) : parseText(inputPath, mesh);
    if (!parsed) { std::cerr << "Cannot parse mesh or mesh has no triangles. OBJ supports v/f and polygon fan triangulation.\n"; return 2; }

    BuiltMesh built = build(mesh, 128);
    std::string error;
    if (!validate(built, &error)) { std::cerr << "Mesh validation failed: " << error << '\n'; return 1; }
    const std::filesystem::path outputPath = irrcry::tools::pathFromUtf8(argv[2]);
    irrcry::tools::createParentDirectories(outputPath);
    if (!saveEAsset(outputPath, built, &error)) { std::cerr << "EAsset write failed: " << error << '\n'; return 1; }
    std::cout << "Base mesh: " << built.vertices.size() << " vertices, " << mesh.indices.size()/3u
              << " triangles, " << built.clusters.size() << " meshlets.\n";

    if (!lodRatios.empty()) {
        std::vector<LodLevel> lods;
        if (!buildLodChainQem(mesh, lodRatios, lods, qemOptions, &error)) {
            std::cerr << "QEM LOD generation failed: " << error << '\n'; return 1;
        }
        for (std::size_t i = 0; i < lods.size(); ++i) {
            const auto path = lodPath(outputPath, i + 1);
            if (!saveEAsset(path, lods[i].virtualized, &error)) { std::cerr << "LOD EAsset write failed: " << error << '\n'; return 1; }
            const auto& r = lods[i].simplified;
            std::cout << "LOD" << (i + 1) << " (ratio " << lodRatios[i] << "): " << r.resultTriangles
                      << "/" << r.originalTriangles << " triangles, " << r.collapses << " collapses, error "
                      << r.maximumCollapseError << (r.reachedTarget ? " (target reached)" : " (error/iteration limited)")
                      << " -> " << irrcry::tools::pathToUtf8(path) << '\n';
        }
    }
    return 0;
}
