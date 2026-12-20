#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
namespace irrcry::graphics {
struct FrustumPlane { float x{},y{},z{},distance{}; };
enum class CullingBackend : std::uint8_t { Scalar, SSE2, AVX };
/** SoA sphere-frustum test. Input arrays must each contain count entries. */
void cullSpheres(std::span<const float> x, std::span<const float> y,
                 std::span<const float> z, std::span<const float> radius,
                 std::span<const FrustumPlane> planes, std::span<std::uint8_t> visible) noexcept;
[[nodiscard]] CullingBackend activeCullingBackend() noexcept;
} // namespace irrcry::graphics
