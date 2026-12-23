#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace irrcry::graphics {

enum class RenderPass : std::uint8_t { Opaque=0, Masked=1, Transparent=2, UI=3, Shadow=4, Debug=5 };
struct RenderItemKey {
    RenderPass pass{RenderPass::Opaque};
    std::uint16_t shaderId{};
    std::uint16_t materialInstanceId{};
    std::uint16_t textureAtlasId{};
    float normalizedDepth{}; // [0,1], near=0, far=1
};
/** Layout: pass[3] | shader[12] | material[12] | atlas[12] | depth[25]. */
[[nodiscard]] std::uint64_t makeRenderSortKey(const RenderItemKey&) noexcept;
struct DrawItem { std::uint64_t sortKey{}; std::uint32_t objectId{}; std::uint32_t indexCount{}; };
struct DrawBatch {
    std::uint64_t compatibilityKey{};
    std::size_t firstItem{};
    std::size_t itemCount{};
    std::uint64_t totalIndices{};
    RenderPass pass{RenderPass::Opaque};
};
void sortDrawItems(std::span<DrawItem> items);
/** Build adjacent compatible draw groups after sorting. Transparent groups remain
 * depth ordered; they are never reordered to improve material locality. */
[[nodiscard]] std::vector<DrawBatch> buildDrawBatches(std::span<const DrawItem> sortedItems);
[[nodiscard]] bool passesSmallFeatureCull(float projectedPixelDiameter, float minimumPixels = 1.5f) noexcept;
[[nodiscard]] std::uint32_t quantizeDepth(float normalizedDepth) noexcept;

} // namespace irrcry::graphics
