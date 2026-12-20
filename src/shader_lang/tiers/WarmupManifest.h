#pragma once
#include "shader_lang/tiers/TierVariantCompiler.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::shader::tiers {
struct WarmupEntry { std::string assetPath; Tier tier{Tier::Low}; std::uint64_t variantHash{}; };
class WarmupManifest final {
public:
    bool add(WarmupEntry entry, std::string* error=nullptr);
    [[nodiscard]] const std::vector<WarmupEntry>& entries() const noexcept { return entries_; }
    [[nodiscard]] std::string serialize() const;
    bool parse(std::string_view data, std::string* error=nullptr);
    [[nodiscard]] std::vector<WarmupEntry> forAsset(std::string_view assetPath) const;
private:
    std::vector<WarmupEntry> entries_;
};
}
