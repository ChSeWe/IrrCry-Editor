#pragma once

#include "graphics/vgeom/VirtualGeometry.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace irrcry::graphics::vgeom {

// Garland-Heckbert quadric-error-metric simplification. Error is reported in
// approximate world-space units (sqrt of the accumulated plane quadric).
struct QemOptions {
    float targetTriangleRatio{0.5f};
    std::uint32_t targetTriangleCount{}; // Non-zero takes precedence over ratio.
    float maxError{1.0e30f};
    float boundaryWeight{1000.0f};
    bool preserveBoundaries{true};
    bool preserveTopology{true};
    bool preventFlips{true};
    std::uint32_t maxCollapses{}; // Zero means no additional limit.
};

struct SimplifyResult {
    MeshInput mesh;
    std::uint32_t originalTriangles{};
    std::uint32_t resultTriangles{};
    std::uint32_t collapses{};
    float maximumCollapseError{};
    bool reachedTarget{};
};

bool simplifyQem(const MeshInput& input, const QemOptions& options,
                 SimplifyResult& result, std::string* error = nullptr);

struct LodLevel {
    float targetRatio{1.0f};
    SimplifyResult simplified;
    BuiltMesh virtualized;
};

// Generates independently simplified LODs, ordered from highest to lowest
// detail. Ratio 1.0 is the original mesh and is not included automatically.
bool buildLodChainQem(const MeshInput& input, std::span<const float> targetRatios,
                      std::vector<LodLevel>& levels,
                      const QemOptions& baseOptions = {},
                      std::string* error = nullptr);

} // namespace irrcry::graphics::vgeom
