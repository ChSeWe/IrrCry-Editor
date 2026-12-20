#pragma once
#include "shader_lang/ShaderCompiler.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::shader::tiers {
enum class Tier : std::uint8_t { Low=0, Mid=1, High=2 };
struct Variant { Tier tier{Tier::Low}; std::uint64_t hash{}; Result shader; };
struct TierSelectionInput {
    float projectedAreaPixels{};
    float cameraDistance{};
    Tier maximum{Tier::High};
    float materialMipLevel{}; // Higher mip levels indicate smaller on-screen detail.
};

class TierVariantCompiler final {
public:
    [[nodiscard]] std::vector<Variant> compileAll(std::string_view source, Target target) const;
    [[nodiscard]] Variant compile(std::string_view source, Target target, Tier tier) const;
    [[nodiscard]] static Tier selectTier(TierSelectionInput input) noexcept;
    [[nodiscard]] static const char* tierName(Tier tier) noexcept;
};
}
