#include "engine/TileMap2D.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <sstream>

namespace irrcry::engine {

TileMap2D::TileMap2D(int cols, int rows, int tileSizePx)
    : m_cols(std::max(1, cols))
    , m_rows(std::max(1, rows))
    , m_tileSizePx(std::max(8, tileSizePx)) {
    clear();
}

void TileMap2D::clear() {
    m_cells.assign(static_cast<std::size_t>(m_cols * m_rows), TileCell2D{});
}

void TileMap2D::populateDemoPlatformerMap() {
    clear();
    // Bottom ground floor (rows 18..20)
    for (int x = 0; x < m_cols; ++x) {
        if (x >= 16 && x <= 18) {
            setTile(x, 19, static_cast<int>(TileKind::HazardLava), false);
            continue;
        }
        setTile(x, 18, static_cast<int>(TileKind::AutoTerrainGrass), false);
        setTile(x, 19, static_cast<int>(TileKind::AutoTerrainGrass), false);
        setTile(x, 20, static_cast<int>(TileKind::SolidStone), false);
    }

    // One-Way jump-through platforms
    for (int x = 8; x <= 14; ++x) {
        setTile(x, 14, static_cast<int>(TileKind::OneWayPlatform), false);
    }
    for (int x = 16; x <= 23; ++x) {
        setTile(x, 11, static_cast<int>(TileKind::OneWayPlatform), false);
    }

    // Elevated terrain island
    for (int x = 26; x <= 34; ++x) {
        setTile(x, 14, static_cast<int>(TileKind::AutoTerrainGrass), false);
        setTile(x, 15, static_cast<int>(TileKind::SolidStone), false);
    }

    recomputeBitmasks();
}

void TileMap2D::setTile(int cx, int cy, int tileId, bool autoTileTerrain) {
    if (!isCellInBounds(cx, cy)) return;
    TileCell2D& cell = m_cells[static_cast<std::size_t>(cy * m_cols + cx)];
    cell.tileId = tileId;

    switch (static_cast<TileKind>(tileId)) {
        case TileKind::Empty:
            cell.physicsSolid = false;
            cell.oneWayPlatform = false;
            cell.navWalkable = true;
            break;
        case TileKind::AutoTerrainGrass:
        case TileKind::SolidStone:
            cell.physicsSolid = true;
            cell.oneWayPlatform = false;
            cell.navWalkable = false;
            break;
        case TileKind::OneWayPlatform:
            cell.physicsSolid = true;
            cell.oneWayPlatform = true;
            cell.navWalkable = true;
            break;
        case TileKind::HazardLava:
            cell.physicsSolid = false;
            cell.oneWayPlatform = false;
            cell.navWalkable = false;
            break;
        default:
            cell.physicsSolid = true;
            cell.oneWayPlatform = false;
            cell.navWalkable = false;
            break;
    }

    if (autoTileTerrain) {
        recomputeBitmasks();
    }
}

void TileMap2D::setTileCell(int cx, int cy, const TileCell2D& cell) {
    if (!isCellInBounds(cx, cy)) return;
    m_cells[static_cast<std::size_t>(cy * m_cols + cx)] = cell;
}

TileCell2D TileMap2D::getTile(int cx, int cy) const {
    if (!isCellInBounds(cx, cy)) return {};
    return m_cells[static_cast<std::size_t>(cy * m_cols + cx)];
}

void TileMap2D::recomputeBitmasks() {
    auto sameTerrain = [&](int x, int y, int selfId) -> bool {
        if (!isCellInBounds(x, y)) return false;
        return m_cells[static_cast<std::size_t>(y * m_cols + x)].tileId == selfId;
    };

    for (int y = 0; y < m_rows; ++y) {
        for (int x = 0; x < m_cols; ++x) {
            TileCell2D& cell = m_cells[static_cast<std::size_t>(y * m_cols + x)];
            if (cell.tileId == 0) {
                cell.bitmask = 0;
                continue;
            }
            std::uint8_t mask = 0;
            if (sameTerrain(x, y - 1, cell.tileId)) mask |= 1; // North
            if (sameTerrain(x + 1, y, cell.tileId)) mask |= 2; // East
            if (sameTerrain(x, y + 1, cell.tileId)) mask |= 4; // South
            if (sameTerrain(x - 1, y, cell.tileId)) mask |= 8; // West
            cell.bitmask = mask;
        }
    }
}

std::vector<core::Vec2> TileMap2D::findPathPx(
    const core::Vec2& startPx,
    const core::Vec2& goalPx,
    const std::vector<core::Rect2D>& dynamicObstaclesPx
) const {
    auto toCell = [&](const core::Vec2& p) -> std::pair<int, int> {
        return {
            std::clamp(static_cast<int>(std::floor(p.x / static_cast<float>(m_tileSizePx))), 0, m_cols - 1),
            std::clamp(static_cast<int>(std::floor(p.y / static_cast<float>(m_tileSizePx))), 0, m_rows - 1)
        };
    };
    auto toWorldCenter = [&](int cx, int cy) -> core::Vec2 {
        return {
            (static_cast<float>(cx) + 0.5f) * static_cast<float>(m_tileSizePx),
            (static_cast<float>(cy) + 0.5f) * static_cast<float>(m_tileSizePx)
        };
    };
    auto isWalkable = [&](int cx, int cy) -> bool {
        if (!isCellInBounds(cx, cy)) return false;
        const TileCell2D& c = m_cells[static_cast<std::size_t>(cy * m_cols + cx)];
        if (!c.navWalkable) return false;
        const core::Vec2 center = toWorldCenter(cx, cy);
        for (const auto& obs : dynamicObstaclesPx) {
            if (obs.contains(center.x, center.y)) return false;
        }
        return true;
    };

    const auto [sx, sy] = toCell(startPx);
    const auto [gx, gy] = toCell(goalPx);
    const int total = m_cols * m_rows;
    const int startIdx = sy * m_cols + sx;
    const int goalIdx = gy * m_cols + gx;

    if (!isWalkable(gx, gy) || startIdx == goalIdx) {
        return {goalPx};
    }

    std::vector<float> gScore(static_cast<std::size_t>(total), 1e9f);
    std::vector<int> cameFrom(static_cast<std::size_t>(total), -1);

    struct NodePQ {
        int idx;
        float f;
        bool operator>(const NodePQ& o) const { return f > o.f; }
    };
    std::priority_queue<NodePQ, std::vector<NodePQ>, std::greater<NodePQ>> open;
    auto heuristic = [&](int x, int y) {
        return static_cast<float>(std::abs(x - gx) + std::abs(y - gy));
    };

    gScore[static_cast<std::size_t>(startIdx)] = 0.0f;
    open.push({startIdx, heuristic(sx, sy)});

    constexpr int kDx[4] = {1, -1, 0, 0};
    constexpr int kDy[4] = {0, 0, 1, -1};

    bool found = false;
    while (!open.empty()) {
        const auto cur = open.top();
        open.pop();
        if (cur.idx == goalIdx) {
            found = true;
            break;
        }
        const int cx = cur.idx % m_cols;
        const int cy = cur.idx / m_cols;
        for (int k = 0; k < 4; ++k) {
            const int nx = cx + kDx[k];
            const int ny = cy + kDy[k];
            if (!isWalkable(nx, ny)) continue;
            const int nIdx = ny * m_cols + nx;
            const float tent = gScore[static_cast<std::size_t>(cur.idx)] + 1.0f;
            if (tent < gScore[static_cast<std::size_t>(nIdx)]) {
                cameFrom[static_cast<std::size_t>(nIdx)] = cur.idx;
                gScore[static_cast<std::size_t>(nIdx)] = tent;
                open.push({nIdx, tent + heuristic(nx, ny)});
            }
        }
    }

    if (!found) {
        return {goalPx};
    }

    std::vector<core::Vec2> path;
    int trace = goalIdx;
    while (trace != -1 && trace != startIdx) {
        path.push_back(toWorldCenter(trace % m_cols, trace / m_cols));
        trace = cameFrom[static_cast<std::size_t>(trace)];
    }
    std::reverse(path.begin(), path.end());
    if (!path.empty()) path.back() = goalPx;
    return path;
}

core::Vec2 TileMap2D::computeRvoAvoidanceVelocity(
    const core::Vec2& selfPosPx,
    const core::Vec2& desiredVelPx,
    float radiusPx,
    const std::vector<std::pair<core::Vec2, float>>& neighborAgents
) const {
    core::Vec2 adjusted = desiredVelPx;
    for (const auto& [otherPos, otherRadius] : neighborAgents) {
        const core::Vec2 diff = selfPosPx - otherPos;
        const float dist = std::sqrt(diff.x * diff.x + diff.y * diff.y);
        const float safeDist = radiusPx + otherRadius + 8.0f;
        if (dist > 1e-4f && dist < safeDist) {
            const float push = ((safeDist - dist) / safeDist) * 140.0f;
            adjusted.x += (diff.x / dist) * push;
            adjusted.y += (diff.y / dist) * push;
        }
    }
    return adjusted;
}

std::string TileMap2D::serializeTiles() const {
    std::ostringstream oss;
    oss << m_cols << 'x' << m_rows << 'x' << m_tileSizePx << ':';
    for (std::size_t i = 0; i < m_cells.size(); ++i) {
        if (m_cells[i].tileId != 0) {
            oss << i << '=' << m_cells[i].tileId << ';';
        }
    }
    return oss.str();
}

bool TileMap2D::deserializeTiles(const std::string& encoded) {
    const std::size_t colon = encoded.find(':');
    if (colon == std::string::npos) return false;
    clear();

    const std::string body = encoded.substr(colon + 1);
    std::size_t start = 0;
    while (start < body.size()) {
        const std::size_t semi = body.find(';', start);
        const std::string tok = (semi == std::string::npos) ? body.substr(start) : body.substr(start, semi - start);
        if (const auto eq = tok.find('='); eq != std::string::npos) {
            try {
                const int idx = std::stoi(tok.substr(0, eq));
                const int tid = std::stoi(tok.substr(eq + 1));
                if (idx >= 0 && idx < m_cols * m_rows) {
                    setTile(idx % m_cols, idx / m_cols, tid, false);
                }
            } catch (...) {}
        }
        if (semi == std::string::npos) break;
        start = semi + 1;
    }
    recomputeBitmasks();
    return true;
}

} // namespace irrcry::engine
