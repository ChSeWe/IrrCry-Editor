#include "runtime/NavigationGrid.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace irrcry::runtime {

NavigationGrid::NavigationGrid(int width, int height, bool defaultWalkable) {
    constexpr std::size_t MaxCells = 4u * 1024u * 1024u;
    const int safeWidth = std::max(width, 0);
    const int safeHeight = std::max(height, 0);
    const auto cells = static_cast<std::uint64_t>(safeWidth) * static_cast<std::uint64_t>(safeHeight);
    if (cells > MaxCells) return;
    m_width = safeWidth;
    m_height = safeHeight;
    m_walkable.assign(static_cast<std::size_t>(cells), defaultWalkable ? 1u : 0u);
}

bool NavigationGrid::setWalkable(int x, int y, bool walkable) noexcept {
    if (x < 0 || y < 0 || x >= m_width || y >= m_height) return false;
    m_walkable[static_cast<std::size_t>(index(x, y))] = walkable ? 1u : 0u;
    return true;
}

bool NavigationGrid::isWalkable(int x, int y) const noexcept {
    return x >= 0 && y >= 0 && x < m_width && y < m_height && m_walkable[static_cast<std::size_t>(index(x, y))] != 0u;
}

std::vector<GridCell> NavigationGrid::findPath(GridCell start, GridCell goal, bool allowDiagonal) const {
    Profiler::Scope profile(Profiler::global(), "Navigation.FindPath");
    if (!isWalkable(start.x, start.y) || !isWalkable(goal.x, goal.y)) return {};
    if (start == goal) return {start};
    const int count = m_width * m_height;
    const float inf = std::numeric_limits<float>::infinity();
    std::vector<float> g(static_cast<std::size_t>(count), inf);
    std::vector<int> parent(static_cast<std::size_t>(count), -1);
    std::vector<std::uint8_t> closed(static_cast<std::size_t>(count), 0u);
    struct Item { float f; int idx; bool operator>(const Item& rhs) const noexcept { return f > rhs.f; } };
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    const int startIdx = index(start.x, start.y), goalIdx = index(goal.x, goal.y);
    const auto heuristic = [&](int x, int y) {
        const float dx = static_cast<float>(std::abs(goal.x - x));
        const float dy = static_cast<float>(std::abs(goal.y - y));
        return allowDiagonal ? std::max(dx, dy) + 0.41421356f * std::min(dx, dy) : dx + dy;
    };
    g[static_cast<std::size_t>(startIdx)] = 0.0f;
    open.push({heuristic(start.x, start.y), startIdx});
    static constexpr int dx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static constexpr int dy[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    while (!open.empty()) {
        const int cur = open.top().idx; open.pop();
        if (closed[static_cast<std::size_t>(cur)]) continue;
        if (cur == goalIdx) break;
        closed[static_cast<std::size_t>(cur)] = 1u;
        const int cx = cur % m_width, cy = cur / m_width;
        for (int dir = 0; dir < (allowDiagonal ? 8 : 4); ++dir) {
            const int nx = cx + dx[dir], ny = cy + dy[dir];
            if (!isWalkable(nx, ny)) continue;
            const bool diagonal = dx[dir] != 0 && dy[dir] != 0;
            if (diagonal && (!isWalkable(cx + dx[dir], cy) || !isWalkable(cx, cy + dy[dir]))) continue;
            const int next = index(nx, ny);
            if (closed[static_cast<std::size_t>(next)]) continue;
            const float candidate = g[static_cast<std::size_t>(cur)] + (diagonal ? 1.41421356f : 1.0f);
            if (candidate < g[static_cast<std::size_t>(next)]) {
                g[static_cast<std::size_t>(next)] = candidate;
                parent[static_cast<std::size_t>(next)] = cur;
                open.push({candidate + heuristic(nx, ny), next});
            }
        }
    }
    if (parent[static_cast<std::size_t>(goalIdx)] == -1) return {};
    std::vector<GridCell> path;
    for (int at = goalIdx; at != -1; at = parent[static_cast<std::size_t>(at)]) {
        path.push_back({at % m_width, at / m_width});
        if (at == startIdx) break;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

} // namespace irrcry::runtime
