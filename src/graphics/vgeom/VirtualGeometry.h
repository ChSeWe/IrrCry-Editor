#pragma once

#include "core/Types.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace irrcry::graphics::vgeom {

struct Vertex { core::Vec3 position{}; };
struct MeshInput {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct Cluster {
    std::vector<std::uint32_t> vertices;       // Indices into BuiltMesh::vertices.
    std::vector<std::uint16_t> localIndices;   // Three indices per triangle.
    core::Vec3 center{};
    float radius{};
    float error{};
    core::Vec3 coneAxis{0, 0, 1};
    float coneCutoff{-1.0f};
};

struct HierarchyNode {
    core::Vec3 center{};
    float radius{};
    float error{};
    std::uint32_t firstCluster{};
    std::uint32_t clusterCount{};
    std::uint32_t left{~0u};
    std::uint32_t right{~0u};
};

struct BuiltMesh {
    std::vector<Vertex> vertices;
    std::vector<Cluster> clusters;
    std::vector<HierarchyNode> nodes;
    std::uint32_t rootNode{~0u};
    std::uint32_t maxTrianglesPerCluster{128};
    std::uint32_t maxVerticesPerCluster{64};
};

struct Plane { core::Vec3 normal{}; float distance{}; };
struct View {
    std::array<Plane, 6> planes{};
    core::Vec3 camera{};
    float pixelScale{1.0f}; // Projection scale in pixels (e.g. viewportHeight / 2*tan(fov/2)).
    float minPixels{0.5f};
};

enum class DepthConvention : std::uint8_t { Standard, ReversedZ };

// Meshlet limits: max 128 triangles and max 64 vertices by default. Triangle
// clustering is adjacency-aware and deterministic for a fixed input ordering.
BuiltMesh build(const MeshInput& input, std::uint32_t maxTriangles = 128,
                std::uint32_t maxVertices = 64);
bool validate(const BuiltMesh& mesh, std::string* error = nullptr);
std::vector<std::uint32_t> cullCpu(const BuiltMesh& mesh, const View& view);
bool saveEAsset(const std::filesystem::path& path, const BuiltMesh& mesh,
                std::string* error = nullptr);
bool loadEAsset(const std::filesystem::path& path, BuiltMesh& mesh,
                std::string* error = nullptr);

class HzbPyramid {
public:
    bool build(const float* depth, int width, int height,
               DepthConvention convention = DepthConvention::Standard);
    bool occluded(int x, int y, int width, int height, float nearestDepth) const;
    [[nodiscard]] int levels() const noexcept { return static_cast<int>(m_levels.size()); }
    [[nodiscard]] int width() const noexcept { return m_levels.empty() ? 0 : m_levels.front().width; }
    [[nodiscard]] int height() const noexcept { return m_levels.empty() ? 0 : m_levels.front().height; }
private:
    struct Level { int width{}, height{}; std::vector<float> depth; };
    DepthConvention m_convention{DepthConvention::Standard};
    std::vector<Level> m_levels;
};

enum class RenderPath { ClassicLod, Virtualized };
RenderPath choosePath(bool enabled, bool gl43, bool bufferStorage) noexcept;

} // namespace irrcry::graphics::vgeom
