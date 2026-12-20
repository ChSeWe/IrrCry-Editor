#include "graphics/lighting/InstantRadianceCache.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace irrcry::graphics::lighting {
namespace { std::size_t mix(std::size_t h,std::size_t v) noexcept{return h^(v+static_cast<std::size_t>(0x9e3779b97f4a7c15ull)+(h<<6u)+(h>>2u));}
std::int32_t quantCell(float v,float size) noexcept {
    if (!std::isfinite(v)) return 0;
    const double q=std::floor(static_cast<double>(v)/static_cast<double>(size));
    return static_cast<std::int32_t>(std::clamp(q,static_cast<double>(std::numeric_limits<std::int32_t>::min()),static_cast<double>(std::numeric_limits<std::int32_t>::max())));
}
}
std::size_t InstantRadianceCache::CellHash::operator()(const Cell& c) const noexcept {std::size_t h=std::hash<std::int32_t>{}(c.x);h=mix(h,std::hash<std::int32_t>{}(c.y));return mix(h,std::hash<std::int32_t>{}(c.z));}
InstantRadianceCache::InstantRadianceCache(CacheConfig c):config_(c){if(!std::isfinite(config_.cellSize)||config_.cellSize<=0)config_.cellSize=2.0f;config_.maxAgeFrames=std::clamp(config_.maxAgeFrames,1u,16u);config_.maxEntries=std::max<std::size_t>(1,config_.maxEntries);if(!std::isfinite(config_.blendFactor))config_.blendFactor=0.25f;config_.blendFactor=std::clamp(config_.blendFactor,0.0f,1.0f);entries_.reserve(std::min<std::size_t>(config_.maxEntries,4096));}
InstantRadianceCache::Cell InstantRadianceCache::cell(Vec3 p) const noexcept{return {quantCell(p.x,config_.cellSize),quantCell(p.y,config_.cellSize),quantCell(p.z,config_.cellSize)};}
std::uint16_t InstantRadianceCache::quantize(float v) noexcept {if(!std::isfinite(v))v=0;return static_cast<std::uint16_t>(std::lround(std::clamp(v,0.0f,64.0f)*(65535.0f/64.0f)));}
float InstantRadianceCache::dequantize(std::uint16_t v) noexcept{return static_cast<float>(v)*(64.0f/65535.0f);}
void InstantRadianceCache::update(Vec3 p,Radiance r,std::uint64_t frame){if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return;const auto k=cell(p);auto it=entries_.find(k);if(it==entries_.end()){if(entries_.size()>=config_.maxEntries)prune(frame);if(entries_.size()>=config_.maxEntries){auto oldest=entries_.begin();for(auto x=entries_.begin();x!=entries_.end();++x)if(x->second.lastFrame<oldest->second.lastFrame)oldest=x;entries_.erase(oldest);++stats_.evictions;}Entry e{quantize(r.r),quantize(r.g),quantize(r.b),frame,1};entries_.emplace(k,e);stats_.entries=entries_.size();return;}auto& e=it->second;const float a=(frame>e.lastFrame && frame-e.lastFrame>1)?1.0f:config_.blendFactor;const auto blend=[&](std::uint16_t old,float value){return quantize(dequantize(old)*(1.0f-a)+std::clamp(std::isfinite(value)?value:0.0f,0.0f,64.0f)*a);};e.r=blend(e.r,r.r);e.g=blend(e.g,r.g);e.b=blend(e.b,r.b);e.lastFrame=frame;++e.samples;}
bool InstantRadianceCache::sample(Vec3 p,std::uint64_t frame,Radiance& out) noexcept {if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)){++stats_.misses;return false;}auto it=entries_.find(cell(p));if(it==entries_.end()||frame<it->second.lastFrame||frame-it->second.lastFrame>config_.maxAgeFrames){++stats_.misses;return false;}out={dequantize(it->second.r),dequantize(it->second.g),dequantize(it->second.b)};++stats_.hits;return true;}
void InstantRadianceCache::prune(std::uint64_t frame){for(auto it=entries_.begin();it!=entries_.end();)if(frame>=it->second.lastFrame&&frame-it->second.lastFrame>config_.maxAgeFrames)it=entries_.erase(it);else ++it;stats_.entries=entries_.size();}
void InstantRadianceCache::clear() noexcept {entries_.clear();stats_={};}
CacheStats InstantRadianceCache::stats() const noexcept {auto s=stats_;s.entries=entries_.size();return s;}
} // namespace irrcry::graphics::lighting
