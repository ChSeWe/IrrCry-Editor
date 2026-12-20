#pragma once

#include <cstdint>
#include <vector>

namespace irrcry::runtime {

struct GridCell final { int x{0}; int y{0}; constexpr bool operator==(const GridCell&) const noexcept = default; };

/** Reusable A* navigation grid with an allocation-bounded node workspace. */
class NavigationGrid final {
public:
    NavigationGrid(int width, int height, bool defaultWalkable = true);
    [[nodiscard]] int width() const noexcept { return m_width; }
    [[nodiscard]] int height() const noexcept { return m_height; }
    bool setWalkable(int x, int y, bool walkable) noexcept;
    [[nodiscard]] bool isWalkable(int x, int y) const noexcept;
    [[nodiscard]] std::vector<GridCell> findPath(GridCell start, GridCell goal, bool allowDiagonal = true) const;

private:
    [[nodiscard]] int index(int x, int y) const noexcept { return y * m_width + x; }
    int m_width{0};
    int m_height{0};
    std::vector<std::uint8_t> m_walkable;
};

} // namespace irrcry::runtime
