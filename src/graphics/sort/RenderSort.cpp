#include "graphics/sort/RenderSort.h"
#include <cmath>
#include <limits>
namespace irrcry::graphics {
std::uint32_t quantizeDepth(float v) noexcept { constexpr std::uint32_t Max=(1u<<25u)-1u;if(!std::isfinite(v))v=1.0f;v=std::clamp(v,0.0f,1.0f);return static_cast<std::uint32_t>(v*static_cast<float>(Max)+0.5f); }
std::uint64_t makeRenderSortKey(const RenderItemKey& i) noexcept {
    const auto pass=std::min<std::uint8_t>(static_cast<std::uint8_t>(i.pass),7u);
    const auto shader=static_cast<std::uint64_t>(i.shaderId&0x0fffu);
    const auto material=static_cast<std::uint64_t>(i.materialInstanceId&0x0fffu);
    const auto atlas=static_cast<std::uint64_t>(i.textureAtlasId&0x0fffu);
    const auto depth=static_cast<std::uint64_t>(quantizeDepth(i.normalizedDepth));
    if (i.pass == RenderPass::Transparent) {
        // Transparency must be globally far-to-near. Putting material state before
        // depth (as for opaque geometry) breaks alpha blending across materials.
        const auto farToNear=((1ull<<25u)-1ull)-depth;
        return (static_cast<std::uint64_t>(pass)<<61u) |
               (farToNear<<36u) | (shader<<24u) | (material<<12u) | atlas;
    }
    // Opaque/masked geometry prioritizes state locality, then front-to-back depth.
    return (static_cast<std::uint64_t>(pass)<<61u) | (shader<<49u) |
           (material<<37u) | (atlas<<25u) | depth;
}
void sortDrawItems(std::span<DrawItem> items){std::sort(items.begin(),items.end(),[](const DrawItem&a,const DrawItem&b){if(a.sortKey!=b.sortKey)return a.sortKey<b.sortKey;return a.objectId<b.objectId;});}
std::vector<DrawBatch> buildDrawBatches(std::span<const DrawItem> items) {
    std::vector<DrawBatch> batches;
    batches.reserve(items.size());
    constexpr std::uint64_t DepthMask=(1ull<<25u)-1ull;
    for (std::size_t i=0; i<items.size(); ++i) {
        const auto key=items[i].sortKey;
        const auto passValue=static_cast<std::uint8_t>((key>>61u)&0x7u);
        const auto pass=static_cast<RenderPass>(passValue);
        const auto compatibilityKey = pass==RenderPass::Transparent
            ? ((key>>24u)&0x0fffull)<<24u | ((key>>12u)&0x0fffull)<<12u | (key&0x0fffull)
            : (key & ~DepthMask);
        if (batches.empty() || batches.back().compatibilityKey!=compatibilityKey || batches.back().pass!=pass) {
            batches.push_back({compatibilityKey,i,1,items[i].indexCount,pass});
        } else {
            auto& batch=batches.back();
            ++batch.itemCount;
            if (items[i].indexCount > std::numeric_limits<std::uint64_t>::max()-batch.totalIndices)
                batch.totalIndices=std::numeric_limits<std::uint64_t>::max();
            else batch.totalIndices+=items[i].indexCount;
        }
    }
    return batches;
}
bool passesSmallFeatureCull(float px,float min) noexcept{return std::isfinite(px)&&std::isfinite(min)&&px>=std::max(0.0f,min);}
} // namespace irrcry::graphics
