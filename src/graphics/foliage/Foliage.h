#pragma once
#include "streaming/WorldStreaming.h"
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::graphics::foliage {
struct Color8 { std::uint8_t r{255},g{255},b{255},a{255}; };
struct GrassTuft { streaming::Vec3 position{}; float width{0.6f}; float height{1.0f}; float rotation{}; Color8 color{}; };
struct GrassVertex { float x{},y{},z{},u{},v{}; Color8 color{}; };
struct GrassPatchMesh {
    std::uint64_t patchId{};
    streaming::CellCoord cell{};
    std::vector<GrassVertex> vertices;
    std::vector<std::uint32_t> indices;
    bool alphaClip{true};
};
/** Converts many tufts into one indexed patch mesh (two crossed quads per tuft). */
[[nodiscard]] GrassPatchMesh buildGrassPatch(std::uint64_t id, streaming::CellCoord cell,
                                             const std::vector<GrassTuft>& tufts,
                                             std::size_t maxTufts = 4096);

enum class FoliageRepresentation : std::uint8_t { MeshPatch, Billboard, CrossImposter, Culled };
struct FoliageLodPolicy {
    float meshDistance{90.0f};
    float billboardDistance{420.0f};
    float cullDistance{1200.0f};
    float densityFar{0.35f};
    float cellSize{128.0f};
};
struct FoliageBatch {
    FoliageRepresentation representation{};
    std::string atlas;
    streaming::CellCoord cell{};
    std::size_t instanceCount{};
    streaming::Vec3 center{};
    std::uint64_t stableSeed{};
    float patchExtent{128.0f};
    // Atlas rectangle in OBJ/OpenGL bottom-left UV coordinates: u0,v0,u1,v1.
    std::array<float, 4> atlasUvRect{0.0f, 0.0f, 1.0f, 1.0f};
};
struct FoliageCell {
    streaming::CellCoord cell{};
    streaming::Vec3 center{};
    std::string billboardAtlas;
    std::size_t meshTuftCount{};
    std::size_t billboardCount{};
    std::uint64_t stableSeed{};
    float patchExtent{128.0f};
    std::array<float, 4> atlasUvRect{0.0f, 0.0f, 1.0f, 1.0f};
};
class FoliageManager final {
public:
    explicit FoliageManager(FoliageLodPolicy policy = {});
    void upsert(FoliageCell cell);
    bool remove(streaming::CellCoord cell);
    void clear() noexcept { cells_.clear(); }
    void setCellSize(float cellSize) noexcept;
    [[nodiscard]] std::vector<FoliageBatch> buildBatches(streaming::Vec3 camera,
                                                         float distanceDensity = 1.0f) const;
    /** Reuses caller capacity; recommended for a per-frame runtime loop. */
    void buildBatches(streaming::Vec3 camera, std::vector<FoliageBatch>& output,
                      float distanceDensity = 1.0f) const;
private:
    FoliageLodPolicy policy_;
    std::unordered_map<streaming::CellCoord,FoliageCell,streaming::CellCoordHash> cells_;
};

} // namespace irrcry::graphics::foliage
