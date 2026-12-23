#pragma once

#include "core/Types.h"

#include <cstdint>
#include <string>
#include <vector>

namespace irrcry::engine {

enum class TileKind : int {
    Empty = 0,
    AutoTerrainGrass = 1,
    OneWayPlatform = 2,
    SolidStone = 3,
    HazardLava = 4
};

struct TileCell2D {
    int tileId{0};
    std::uint8_t bitmask{0}; // 4-bit: 1=N, 2=E, 4=S, 8=W
    bool physicsSolid{false};
    bool oneWayPlatform{false};
    bool navWalkable{true};
};

/**
 * @brief Native pixel-space TileMap with 4-bit Auto-Tiling Terrain Sets,
 *        per-tile Physics/One-Way flags, Navigation layer, and A* + RVO Nav2D pathfinding.
 */
class TileMap2D final {
public:
    TileMap2D(int cols = 42, int rows = 24, int tileSizePx = 32);

    void clear();
    void populateDemoPlatformerMap();

    void setTile(int cx, int cy, int tileId, bool autoTileTerrain = true);
    void setTileCell(int cx, int cy, const TileCell2D& cell);
    [[nodiscard]] TileCell2D getTile(int cx, int cy) const;

    void recomputeBitmasks();

    [[nodiscard]] int cols() const noexcept { return m_cols; }
    [[nodiscard]] int rows() const noexcept { return m_rows; }
    [[nodiscard]] int tileSizePx() const noexcept { return m_tileSizePx; }

    [[nodiscard]] bool isCellInBounds(int cx, int cy) const noexcept {
        return cx >= 0 && cy >= 0 && cx < m_cols && cy < m_rows;
    }

    // --- NavigationServer2D (TileMap Nav Layer + NavigationObstacle2D + RVO) ---
    [[nodiscard]] std::vector<core::Vec2> findPathPx(
        const core::Vec2& startPx,
        const core::Vec2& goalPx,
        const std::vector<core::Rect2D>& dynamicObstaclesPx = {}
    ) const;

    [[nodiscard]] core::Vec2 computeRvoAvoidanceVelocity(
        const core::Vec2& selfPosPx,
        const core::Vec2& desiredVelPx,
        float radiusPx,
        const std::vector<std::pair<core::Vec2, float>>& neighborAgents
    ) const;

    [[nodiscard]] std::string serializeTiles() const;
    bool deserializeTiles(const std::string& encoded);

private:
    int m_cols{42};
    int m_rows{24};
    int m_tileSizePx{32};
    std::vector<TileCell2D> m_cells;
};

} // namespace irrcry::engine
