#include "shader_lang/tiers/TierVariantCompiler.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace irrcry::shader::tiers {
namespace {
std::uint64_t hashText(std::string_view text) noexcept {
    std::uint64_t hash = 1469598103934665603ull;
    for (const char rawByte : text) { hash ^= static_cast<unsigned char>(rawByte); hash *= 1099511628211ull; }
    return hash;
}
CompileOptions optionsFor(Tier tier) {
    CompileOptions o; o.specializeTierStatic=true;
    const bool mid=tier!=Tier::Low, high=tier==Tier::High;
    o.staticValues={{"use_normal_map",mid?"1":"0"},{"use_parallax",high?"1":"0"},
                    {"rim_light",high?"1":"0"},{"use_detail_normal",high?"1":"0"},
                    {"use_specular_lobes",mid?"1":"0"}};
    return o;
}
}
Variant TierVariantCompiler::compile(std::string_view source,Target target,Tier tier) const {
    Variant v;v.tier=tier;v.shader=shader::compile(source,target,optionsFor(tier));
    if(v.shader.success){std::string key(source);key.push_back('\0');key+=v.shader.vertexSource;key.push_back('\0');key+=v.shader.fragmentSource;key+=tierName(tier);v.hash=hashText(key);v.shader.variantHash=v.hash;}
    return v;
}
std::vector<Variant> TierVariantCompiler::compileAll(std::string_view source,Target target) const {
    std::vector<Variant> out;out.reserve(3);for(const auto t:{Tier::Low,Tier::Mid,Tier::High}){auto v=compile(source,target,t);if(!v.shader.success){out.clear();out.push_back(std::move(v));return out;}out.push_back(std::move(v));}return out;
}
Tier TierVariantCompiler::selectTier(TierSelectionInput in) noexcept {
    const float area=std::max(0.0f,std::isfinite(in.projectedAreaPixels)?in.projectedAreaPixels:0.0f);
    const float distance=std::max(0.0f,std::isfinite(in.cameraDistance)?in.cameraDistance:0.0f);
    const float mip=std::max(0.0f,std::isfinite(in.materialMipLevel)?in.materialMipLevel:0.0f);
    Tier requested=Tier::High;
    if(area<64.0f||distance>300.0f||mip>=4.0f)requested=Tier::Low;
    else if(area<512.0f||distance>100.0f||mip>=2.0f)requested=Tier::Mid;
    return static_cast<unsigned>(requested)>static_cast<unsigned>(in.maximum)?in.maximum:requested;
}
const char* TierVariantCompiler::tierName(Tier t) noexcept {switch(t){case Tier::Low:return "TIER_LOW";case Tier::Mid:return "TIER_MID";case Tier::High:return "TIER_HIGH";}return "TIER_LOW";}
}
