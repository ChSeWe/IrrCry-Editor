#include "core/CpuFeatures.h"

#include <cstdint>

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    #include <intrin.h>
#elif (defined(__i386__) || defined(__x86_64__)) && (defined(__GNUC__) || defined(__clang__))
    #include <cpuid.h>
#endif

namespace irrcry::core {
namespace {

#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
void cpuid(std::uint32_t leaf, std::uint32_t subleaf, int regs[4]) noexcept {
    __cpuidex(regs, static_cast<int>(leaf), static_cast<int>(subleaf));
}
std::uint64_t readXcr0() noexcept {
    return _xgetbv(0);
}
#elif (defined(__i386__) || defined(__x86_64__)) && (defined(__GNUC__) || defined(__clang__))
std::uint64_t readXcr0() noexcept {
    std::uint32_t eax = 0;
    std::uint32_t edx = 0;
    __asm__ volatile("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
    return (static_cast<std::uint64_t>(edx) << 32u) | eax;
}
#endif

} // namespace

bool CpuFeatures::isX86() noexcept {
#if defined(_M_X64) || defined(_M_IX86) || defined(__i386__) || defined(__x86_64__)
    return true;
#else
    return false;
#endif
}

CpuFeatures CpuFeatures::detect() noexcept {
    CpuFeatures features{};
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int regs[4]{};
    __cpuid(regs, 0);
    const auto maxLeaf = static_cast<std::uint32_t>(regs[0]);
    if (maxLeaf < 1u) return features;

    cpuid(1u, 0u, regs);
    const auto ecx = static_cast<std::uint32_t>(regs[2]);
    const auto edx = static_cast<std::uint32_t>(regs[3]);
    features.sse2 = (edx & (1u << 26u)) != 0u;
    features.sse41 = (ecx & (1u << 19u)) != 0u;
    features.sse42 = (ecx & (1u << 20u)) != 0u;

    const bool osxsave = (ecx & (1u << 27u)) != 0u;
    const bool cpuAvx = (ecx & (1u << 28u)) != 0u;
    const bool osSupportsAvx = osxsave && ((readXcr0() & 0x6u) == 0x6u);
    features.avx = cpuAvx && osSupportsAvx;

    if (maxLeaf >= 7u) {
        cpuid(7u, 0u, regs);
        features.avx2 = features.avx &&
            ((static_cast<std::uint32_t>(regs[1]) & (1u << 5u)) != 0u);
    }
#elif (defined(__i386__) || defined(__x86_64__)) && (defined(__GNUC__) || defined(__clang__))
    const unsigned int maxLeaf = __get_cpuid_max(0u, nullptr);
    if (maxLeaf < 1u) return features;

    unsigned int eax = 0;
    unsigned int ebx = 0;
    unsigned int ecx = 0;
    unsigned int edx = 0;
    if (!__get_cpuid(1u, &eax, &ebx, &ecx, &edx)) return features;
    features.sse2 = (edx & (1u << 26u)) != 0u;
    features.sse41 = (ecx & (1u << 19u)) != 0u;
    features.sse42 = (ecx & (1u << 20u)) != 0u;

    const bool osxsave = (ecx & (1u << 27u)) != 0u;
    const bool cpuAvx = (ecx & (1u << 28u)) != 0u;
    const bool osSupportsAvx = osxsave && ((readXcr0() & 0x6u) == 0x6u);
    features.avx = cpuAvx && osSupportsAvx;

    if (maxLeaf >= 7u) {
        __cpuid_count(7u, 0u, eax, ebx, ecx, edx);
        features.avx2 = features.avx && ((ebx & (1u << 5u)) != 0u);
    }
#endif
    return features;
}

} // namespace irrcry::core
