#include "graphics/sort/RenderSort.h"
#include <cmath>
namespace irrcry::graphics {
std::uint32_t quantizeDepth(float v) noexcept { constexpr std::uint32_t Max=(1u<<25u)-1u;if(!std::isfinite(v))v=1.0f;v=std::clamp(v,0.0f,1.0f);return static_cast<std::uint32_t>(v*static_cast<float>(Max)+0.5f); }
std::uint64_t makeRenderSortKey(const RenderItemKey& i) noexcept {
    const auto pass=std::min<std::uint8_t>(static_cast<std::uint8_t>(i.pass),7u);
    const auto shader=static_cast<std::uint64_t>(i.shaderId&0x0fffu);
    const auto material=static_cast<std::uint64_t>(i.materialInstanceId&0x0fffu);
    const auto atlas=static_cast<std::uint64_t>(i.textureAtlasId&0x0fffu);
    auto depth=quantizeDepth(i.normalizedDepth);
    if(i.pass==RenderPass::Transparent)depth=((1u<<25u)-1u)-depth; // ascending key is far-to-near
    return (static_cast<std::uint64_t>(pass)<<61u)|(shader<<49u)|(material<<37u)|(atlas<<25u)|depth;
}
void sortDrawItems(std::span<DrawItem> items){std::sort(items.begin(),items.end(),[](const DrawItem&a,const DrawItem&b){if(a.sortKey!=b.sortKey)return a.sortKey<b.sortKey;return a.objectId<b.objectId;});}
bool passesSmallFeatureCull(float px,float min) noexcept{return std::isfinite(px)&&std::isfinite(min)&&px>=std::max(0.0f,min);}
} // namespace irrcry::graphics
