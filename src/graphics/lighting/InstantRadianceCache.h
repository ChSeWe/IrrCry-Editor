#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace irrcry::graphics::lighting {

struct Vec3 { float x{}, y{}, z{}; };
struct Radiance { float r{}, g{}, b{}; };
struct CacheConfig {
    float cellSize{2.0f};
    std::uint32_t maxAgeFrames{3};
    std::size_t maxEntries{65536};
    float blendFactor{0.25f};
};
struct CacheStats { std::size_t entries{}; std::size_t hits{}; std::size_t misses{}; std::size_t evictions{}; };

/** Quantized, spatially hashed short-lived irradiance cache. It intentionally retains
 * only a few frames of local radiance and does not accumulate long temporal light trails. */
class InstantRadianceCache final {
public:
    explicit InstantRadianceCache(CacheConfig config = {});
    void update(Vec3 worldPosition, Radiance radiance, std::uint64_t frame);
    [[nodiscard]] bool sample(Vec3 worldPosition, std::uint64_t frame, Radiance& out) noexcept;
    void prune(std::uint64_t frame);
    void clear() noexcept;
    [[nodiscard]] CacheStats stats() const noexcept;
private:
    struct Cell { std::int32_t x{},y{},z{}; friend bool operator==(const Cell&,const Cell&)=default; };
    struct CellHash { std::size_t operator()(const Cell&) const noexcept; };
    struct Entry { std::uint16_t r{},g{},b{}; std::uint64_t lastFrame{}; std::uint32_t samples{}; };
    CacheConfig config_;
    std::unordered_map<Cell,Entry,CellHash> entries_;
    mutable CacheStats stats_{};
    [[nodiscard]] Cell cell(Vec3) const noexcept;
    [[nodiscard]] static std::uint16_t quantize(float) noexcept;
    [[nodiscard]] static float dequantize(std::uint16_t) noexcept;
};

} // namespace irrcry::graphics::lighting
