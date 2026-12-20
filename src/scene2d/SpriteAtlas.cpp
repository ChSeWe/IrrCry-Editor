#include "scene2d/SpriteAtlas.h"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace irrcry::scene2d {

AtlasResult packAtlas(std::vector<SpriteRect> sprites, int maxWidth, int maxHeight, int padding) {
    AtlasResult result;
    if (maxWidth <= 0 || maxHeight <= 0 || padding < 0 ||
        padding > maxWidth / 2 || padding > maxHeight / 2) return result;
    if (sprites.empty()) {
        result.width = result.height = 1;
        result.valid = true;
        return result;
    }

    std::unordered_set<std::uint32_t> ids;
    for (const auto& sprite : sprites) {
        if (sprite.width <= 0 || sprite.height <= 0 ||
            sprite.width > maxWidth - 2 * padding ||
            sprite.height > maxHeight - 2 * padding ||
            !ids.insert(sprite.id).second) return {};
    }

    std::stable_sort(sprites.begin(), sprites.end(), [](const auto& a, const auto& b) {
        if (a.height != b.height) return a.height > b.height;
        if (a.width != b.width) return a.width > b.width;
        return a.id < b.id;
    });

    int x = padding;
    int y = padding;
    int rowHeight = 0;
    int usedWidth = 0;
    for (auto& sprite : sprites) {
        if (x > maxWidth - sprite.width - padding) {
            x = padding;
            if (y > maxHeight - rowHeight - padding) return {};
            y += rowHeight + padding;
            rowHeight = 0;
        }
        if (y > maxHeight - sprite.height - padding) return {};
        sprite.x = x;
        sprite.y = y;
        x += sprite.width + padding;
        rowHeight = std::max(rowHeight, sprite.height);
        usedWidth = std::max(usedWidth, x);
    }

    result.width = std::clamp(usedWidth, 1, maxWidth);
    result.height = std::clamp(y + rowHeight + padding, 1, maxHeight);
    result.sprites = std::move(sprites);
    result.valid = true;
    return result;
}

std::vector<SpriteRect> gridSliceRects(int textureWidth, int textureHeight,
                                       int cellWidth, int cellHeight, std::uint32_t firstId) {
    std::vector<SpriteRect> result;
    if (textureWidth <= 0 || textureHeight <= 0 || cellWidth <= 0 || cellHeight <= 0)
        return result;
    const auto columns = textureWidth / cellWidth;
    const auto rows = textureHeight / cellHeight;
    const auto count = static_cast<std::uint64_t>(columns) * static_cast<std::uint64_t>(rows);
    if (count > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max() - firstId))
        return {};
    result.reserve(static_cast<std::size_t>(count));
    std::uint32_t id = firstId;
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            result.push_back({id++, cellWidth, cellHeight, column * cellWidth, row * cellHeight});
        }
    }
    return result;
}

std::vector<core::Vec2> gridSlice(int textureWidth, int textureHeight, int cellWidth, int cellHeight) {
    std::vector<core::Vec2> result;
    const auto rects = gridSliceRects(textureWidth, textureHeight, cellWidth, cellHeight);
    result.reserve(rects.size());
    if (textureWidth <= 0 || textureHeight <= 0) return result;
    for (const auto& rect : rects)
        result.push_back({static_cast<float>(rect.x) / static_cast<float>(textureWidth),
                          static_cast<float>(rect.y) / static_cast<float>(textureHeight)});
    return result;
}

std::vector<core::Vec2> nineSliceQuad(float width, float height, float left, float top,
                                      float right, float bottom) {
    if (!(width > 0.0f) || !(height > 0.0f)) return {};
    left = std::clamp(left, 0.0f, width * 0.5f);
    right = std::clamp(right, 0.0f, width - left);
    top = std::clamp(top, 0.0f, height * 0.5f);
    bottom = std::clamp(bottom, 0.0f, height - top);
    const float xs[] = {0.0f, left, width - right, width};
    const float ys[] = {0.0f, top, height - bottom, height};
    std::vector<core::Vec2> vertices;
    vertices.reserve(16);
    for (const float y : ys)
        for (const float x : xs) vertices.emplace_back(x, y);
    return vertices;
}

} // namespace irrcry::scene2d
