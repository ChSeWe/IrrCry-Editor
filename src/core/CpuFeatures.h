#pragma once

namespace irrcry::core {

/**
 * @brief Runtime CPU feature snapshot used by optional optimized code paths.
 *
 * The shipped baseline remains x86-64/SSE2. Feature bits are informational until
 * an implementation explicitly dispatches to a matching optimized kernel.
 */
struct CpuFeatures final {
    bool sse2{false};
    bool sse41{false};
    bool sse42{false};
    bool avx{false};
    bool avx2{false};

    [[nodiscard]] static CpuFeatures detect() noexcept;
    [[nodiscard]] static bool isX86() noexcept;
};

} // namespace irrcry::core
