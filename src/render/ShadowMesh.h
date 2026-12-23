#pragma once

#include "core/Types.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace irrcry::render {

/** Position-only index buffer intended for depth/shadow passes. */
struct ShadowMesh final {
    std::vector<core::Vec3> positions;
    std::vector<std::uint32_t> indices;
};

/**
 * Builds a compact position-only shadow mesh from a regular indexed mesh.
 * Unreferenced vertices and degenerate triangles are discarded. Vertices are
 * de-duplicated by their exact IEEE float bit pattern so the source topology is
 * reproducible and no tolerance-dependent welding changes silhouette edges.
 */
[[nodiscard]] bool buildShadowMesh(std::span<const core::Vec3> vertices,
                                   std::span<const std::uint32_t> indices,
                                   ShadowMesh& output,
                                   std::string* error = nullptr);

} // namespace irrcry::render
