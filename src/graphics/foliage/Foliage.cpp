#include "graphics/foliage/Foliage.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <limits>

namespace irrcry::graphics::foliage {
namespace {

void addQuad(GrassPatchMesh& out, streaming::Vec3 center, float halfWidth,
             float height, float angle, Color8 color) {
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    const float dx = cosine * halfWidth;
    const float dz = sine * halfWidth;
    const auto base = static_cast<std::uint32_t>(out.vertices.size());
    out.vertices.push_back({center.x - dx, center.y, center.z - dz, 0.0f, 1.0f, color});
    out.vertices.push_back({center.x + dx, center.y, center.z + dz, 1.0f, 1.0f, color});
    out.vertices.push_back({center.x + dx * 0.15f, center.y + height,
                            center.z + dz * 0.15f, 1.0f, 0.0f, color});
    out.vertices.push_back({center.x - dx * 0.15f, center.y + height,
                            center.z - dz * 0.15f, 0.0f, 0.0f, color});
    for (const auto index : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(base + index);
}

float distance(streaming::Vec3 a, streaming::Vec3 b) noexcept {
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    const float z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

bool finite(streaming::Vec3 value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

void normalizeAtlasRect(std::array<float, 4>& rect) {
    for (float& value : rect) {
        if (!std::isfinite(value)) value = 0.0f;
        value = std::clamp(value, 0.0f, 1.0f);
    }
    if (rect[2] <= rect[0] || rect[3] <= rect[1]) rect = {0.0f, 0.0f, 1.0f, 1.0f};
}

} // namespace

FoliageManager::FoliageManager(FoliageLodPolicy policy) : policy_(policy) {
    if (!std::isfinite(policy_.meshDistance) || policy_.meshDistance < 0.0f) policy_.meshDistance = 90.0f;
    if (!std::isfinite(policy_.billboardDistance) || policy_.billboardDistance < policy_.meshDistance)
        policy_.billboardDistance = std::max(420.0f, policy_.meshDistance);
    if (!std::isfinite(policy_.cullDistance) || policy_.cullDistance < policy_.billboardDistance)
        policy_.cullDistance = std::max(1200.0f, policy_.billboardDistance);
    if (!std::isfinite(policy_.densityFar)) policy_.densityFar = 0.35f;
    policy_.densityFar = std::clamp(policy_.densityFar, 0.0f, 1.0f);
    if (!std::isfinite(policy_.cellSize) || policy_.cellSize <= 0.001f) policy_.cellSize = 128.0f;
}

GrassPatchMesh buildGrassPatch(std::uint64_t id, streaming::CellCoord cell,
                               const std::vector<GrassTuft>& tufts, std::size_t maxTufts) {
    GrassPatchMesh out;
    out.patchId = id;
    out.cell = cell;
    const auto count = std::min(tufts.size(), maxTufts);
    out.vertices.reserve(count * 8u);
    out.indices.reserve(count * 12u);
    constexpr float halfTurn = 1.57079632679489661923f;
    for (std::size_t tuftIndex = 0; tuftIndex < count; ++tuftIndex) {
        const auto& tuft = tufts[tuftIndex];
        if (!finite(tuft.position) || !std::isfinite(tuft.width) || !std::isfinite(tuft.height) ||
            !std::isfinite(tuft.rotation)) continue;
        const float width = std::clamp(tuft.width, 0.001f, 4096.0f) * 0.5f;
        const float height = std::clamp(tuft.height, 0.001f, 4096.0f);
        addQuad(out, tuft.position, width, height, tuft.rotation, tuft.color);
        addQuad(out, tuft.position, width, height, tuft.rotation + halfTurn, tuft.color);
    }
    return out;
}

void FoliageManager::upsert(FoliageCell cell) {
    if (!finite(cell.center)) return;
    if (!std::isfinite(cell.patchExtent)) cell.patchExtent = 128.0f;
    cell.patchExtent = std::clamp(cell.patchExtent, 1.0f, 4096.0f);
    normalizeAtlasRect(cell.atlasUvRect);
    cells_.insert_or_assign(cell.cell, std::move(cell));
}

bool FoliageManager::remove(streaming::CellCoord cell) {
    return cells_.erase(cell) != 0;
}

void FoliageManager::setCellSize(float cellSize) noexcept {
    if (std::isfinite(cellSize) && cellSize > 0.001f) policy_.cellSize = cellSize;
}

std::vector<FoliageBatch> FoliageManager::buildBatches(streaming::Vec3 camera,
                                                       float distanceDensity) const {
    std::vector<FoliageBatch> output;
    buildBatches(camera, output, distanceDensity);
    return output;
}

void FoliageManager::buildBatches(streaming::Vec3 camera, std::vector<FoliageBatch>& output,
                                  float distanceDensity) const {
    output.clear();
    if (!finite(camera) || cells_.empty()) return;
    distanceDensity = std::isfinite(distanceDensity)
        ? std::clamp(distanceDensity, 0.0f, 1.0f) : 1.0f;

    // The FoliageCell key uses the same integer world-cell coordinates as WorldStreamer.
    // Query only the camera's cull-radius square instead of scanning every vegetation cell.
    const double size = std::max(0.001, static_cast<double>(policy_.cellSize));
    const double cameraCellX = std::floor(static_cast<double>(camera.x) / size);
    const double cameraCellZ = std::floor(static_cast<double>(camera.z) / size);
    if (cameraCellX < std::numeric_limits<std::int32_t>::min() ||
        cameraCellX > std::numeric_limits<std::int32_t>::max() ||
        cameraCellZ < std::numeric_limits<std::int32_t>::min() ||
        cameraCellZ > std::numeric_limits<std::int32_t>::max()) return;

    const auto centerX = static_cast<std::int64_t>(cameraCellX);
    const auto centerZ = static_cast<std::int64_t>(cameraCellZ);
    const auto radius = static_cast<std::int64_t>(std::clamp(
        std::ceil(std::max(policy_.cullDistance, 0.0f) / policy_.cellSize) + 1.0f, 1.0f, 128.0f));
    const auto side = static_cast<std::size_t>(radius * 2 + 1);
    output.reserve(std::min(cells_.size(), side * side));

    const auto appendCell = [&](streaming::CellCoord coord, const FoliageCell& cell) {
        const float cellDistance = distance(camera, cell.center);
        if (!std::isfinite(cellDistance) || cellDistance > policy_.cullDistance) return;

        if (cellDistance <= policy_.meshDistance) {
            if (cell.meshTuftCount != 0) {
                output.push_back({FoliageRepresentation::MeshPatch, {}, coord,
                    cell.meshTuftCount, cell.center, cell.stableSeed, cell.patchExtent,
                    cell.atlasUvRect});
            }
        } else if (cellDistance <= policy_.billboardDistance) {
            if (!cell.billboardAtlas.empty() && cell.billboardCount != 0) {
                output.push_back({FoliageRepresentation::Billboard, cell.billboardAtlas, coord,
                    cell.billboardCount, cell.center, cell.stableSeed, cell.patchExtent,
                    cell.atlasUvRect});
            } else if (cell.meshTuftCount != 0) {
                output.push_back({FoliageRepresentation::MeshPatch, {}, coord,
                    std::max<std::size_t>(1, cell.meshTuftCount / 2), cell.center,
                    cell.stableSeed, cell.patchExtent, cell.atlasUvRect});
            }
        } else if (!cell.billboardAtlas.empty() && cell.billboardCount != 0) {
            const auto densityCount = static_cast<std::size_t>(std::ceil(
                static_cast<double>(cell.billboardCount) * static_cast<double>(policy_.densityFar) * static_cast<double>(distanceDensity)));
            if (densityCount != 0) {
                output.push_back({FoliageRepresentation::CrossImposter, cell.billboardAtlas, coord,
                    densityCount, cell.center, cell.stableSeed, cell.patchExtent,
                    cell.atlasUvRect});
            }
        }
    };

    for (std::int64_t z = centerZ - radius; z <= centerZ + radius; ++z) {
        if (z < std::numeric_limits<std::int32_t>::min() || z > std::numeric_limits<std::int32_t>::max()) continue;
        for (std::int64_t x = centerX - radius; x <= centerX + radius; ++x) {
            if (x < std::numeric_limits<std::int32_t>::min() || x > std::numeric_limits<std::int32_t>::max()) continue;
            const streaming::CellCoord coord{static_cast<std::int32_t>(x), static_cast<std::int32_t>(z)};
            const auto found = cells_.find(coord);
            if (found != cells_.end()) appendCell(coord, found->second);
        }
    }
    return;
}

} // namespace irrcry::graphics::foliage
