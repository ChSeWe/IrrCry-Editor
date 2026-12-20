/* Portable numerical core of the SM30 port: IEEE binary16 (RNE, software),
 * E4M3FN decode/encode, the canonical publication grid, the cubic SiLU
 * polynomial with its five half publications, and the attention exponential
 * bit trick. Compiles identically as device code (nvcc, CUDA 10.1.x, sm_30)
 * and as host C++ (g++ >= 7 / MSVC 2019, C++14) so every host test exercises
 * exactly the arithmetic the device kernels run.
 *
 * Contract source: upstream docs/numerics.md and src/numeric.h /
 * src/reference.cpp (MIT, vendored oracle copies live in
 * src/numeric/upstream_*.h/.cpp). Every function here is bit-equivalent to
 * its upstream counterpart for the domain the network produces; the host test
 * suite proves that against checked-in fixtures (tests/fixtures/).
 *
 * Portability rules for this header:
 *  - no CUDA headers, no intrinsics, no half2, no fast-math dependence;
 *  - floating-point expressions are written so that no compiler is free to
 *    contract or reassociate them: multi-step roundings use explicit
 *    fma() calls where the contract says "one fma";
 *  - host builds must compile with -ffp-contract=off to keep the plain
 *    multiply+add sequences uncontracted (the CMake files enforce this).
 */
#ifndef NR_SM30_NUM_CORE_H
#define NR_SM30_NUM_CORE_H

#if defined(__CUDACC__)
#define NR_SM30_FN __device__ __host__ inline
#if defined(__CUDA_ARCH__)
/* Device passes only: a real unroll hint. Host compilers see an empty macro
 * (plain "#pragma unroll" would draw -Wunknown-pragmas from GCC under -Wall,
 * and the host build must stay warning-clean at -W4/-Wall -Wextra). */
#define NR_SM30_UNROLL _Pragma("unroll")
#else
#define NR_SM30_UNROLL
#endif
#else
#define NR_SM30_FN inline
#define NR_SM30_UNROLL
#endif

/* Publication/accumulation contract selector. The C ABI header
 * (include/nr_cuda_sm30.h) repeats these values for C callers; keep both in
 * sync. Canonical is the primary contract of this port. */
#ifndef NR_SM30_CONTRACT_ENUM_DEFINED
#define NR_SM30_CONTRACT_ENUM_DEFINED
enum NrSm30Contract {
  NR_SM30_CONTRACT_CANONICAL = 0,   /* roundF16 after every 16-product group;
                                       RNE half->E4M3 publication (upstream) */
  NR_SM30_CONTRACT_BROWSER_V1 = 1,  /* FP32 between groups; RTZ final half;
                                       direct f32->E4 (observed browser) */
};
#endif  /* NR_SM30_CONTRACT_ENUM_DEFINED */

#include <cmath>
#include <cstdint>
#include <cstring>

namespace nrsm30 {

/* ---------------- bit casts ---------------- */

NR_SM30_FN uint32_t f32Bits(float value) {
  uint32_t bits;
#if defined(__CUDA_ARCH__)
  bits = __float_as_uint(value);
#else
  memcpy(&bits, &value, 4);
#endif
  return bits;
}

NR_SM30_FN float f32FromBits(uint32_t bits) {
  float value;
#if defined(__CUDA_ARCH__)
  value = __uint_as_float(bits);
#else
  memcpy(&value, &bits, 4);
#endif
  return value;
}

/* Small host/device primitives. Using the IEEE-754 representation here avoids
 * calling host-only <cmath>/<algorithm> wrappers from CUDA 10.1 device passes.
 * The comparison order in nrMin/nrMax intentionally matches std::min/max. */
NR_SM30_FN bool nrIsNan(float value) { return value != value; }
NR_SM30_FN bool nrIsInf(float value) {
  return (f32Bits(value) & 0x7fffffffu) == 0x7f800000u;
}
NR_SM30_FN bool nrIsFinite(float value) {
  return (f32Bits(value) & 0x7f800000u) != 0x7f800000u;
}
NR_SM30_FN float nrAbs(float value) {
  return f32FromBits(f32Bits(value) & 0x7fffffffu);
}
NR_SM30_FN float nrMin(float a, float b) { return b < a ? b : a; }
NR_SM30_FN float nrMax(float a, float b) { return a < b ? b : a; }

/* ---------------- IEEE binary16 ---------------- */

/* RNE f32 -> f16 on the bit pattern (upstream roundF16 / common.glsl roundF16). */
NR_SM30_FN uint16_t f16Bits(float value) {
  uint32_t bits = f32Bits(value);
  uint32_t sign = (bits >> 16) & 0x8000u;
  uint32_t exponent = (bits >> 23) & 0xffu;
  uint32_t mantissa = bits & 0x7fffffu;
  if (exponent == 0xffu) return (uint16_t)(sign | (mantissa ? 0x7e00u : 0x7c00u));
  int halfExponent = (int)exponent - 112;
  if (halfExponent >= 31) return (uint16_t)(sign | 0x7c00u);
  if (halfExponent <= 0) {
    if (halfExponent < -10) return (uint16_t)sign;
    uint32_t normalized = mantissa | 0x800000u;
    uint32_t shift = (uint32_t)(14 - halfExponent);
    uint32_t rounded = normalized >> shift;
    uint32_t remainder = normalized & ((1u << shift) - 1u);
    uint32_t halfway = 1u << (shift - 1u);
    if (remainder > halfway || (remainder == halfway && (rounded & 1u))) rounded += 1u;
    return (uint16_t)(sign | rounded);
  }
  uint32_t rounded = mantissa >> 13;
  uint32_t remainder = mantissa & 0x1fffu;
  if (remainder > 0x1000u || (remainder == 0x1000u && (rounded & 1u))) {
    rounded += 1u;
    if (rounded == 0x400u) { rounded = 0; halfExponent += 1; }
  }
  if (halfExponent >= 31) return (uint16_t)(sign | 0x7c00u);
  return (uint16_t)(sign | ((uint32_t)halfExponent << 10) | rounded);
}

NR_SM30_FN float f16ToF32(uint16_t bits) {
  uint32_t sign = (uint32_t)(bits & 0x8000u) << 16;
  uint32_t exponent = (bits >> 10) & 0x1fu;
  uint32_t mantissa = bits & 0x3ffu;
  if (exponent == 0) {
    if (mantissa == 0) return f32FromBits(sign);
    int shift = 0;
    while (!(mantissa & 0x400u)) { mantissa <<= 1; shift += 1; }
    mantissa &= 0x3ffu;
    return f32FromBits(sign | ((uint32_t)(113 - shift) << 23) | (mantissa << 13));
  }
  if (exponent == 31) return f32FromBits(sign | 0x7f800000u | (mantissa << 13));
  return f32FromBits(sign | ((exponent + 112u) << 23) | (mantissa << 13));
}

NR_SM30_FN float roundF16(float value) { return f16ToF32(f16Bits(value)); }

/* Round-toward-zero publication into a half bit pattern (browser-compat-v1's
 * final conversion): saturating, like the browser's half conversion - a finite
 * value beyond the half range publishes the largest finite half (0x7bff),
 * never infinity. For finite in-range values the RNE result is one of the two
 * adjacent halves; if RNE chose the one farther from zero, stepping one bit
 * pattern toward zero gives the largest half not exceeding |value| (positive
 * half patterns are ordered, and decrementing across a binade boundary lands
 * on the lower binade's largest subnormal, the correct floor neighbour in
 * both cases). */
NR_SM30_FN uint16_t halfRtzBits(float value) {
  uint32_t sign = (f32Bits(value) & 0x80000000u) ? 0x8000u : 0u;
  if (nrIsNan(value)) return (uint16_t)(sign | 0x7e00u);
  if (!nrIsFinite(value) || nrAbs(value) > 65504.0f)
    return (uint16_t)(sign | 0x7bffu);  /* saturating RTZ */
  uint16_t bits = f16Bits(value);
  if (f16ToF32(bits) != value && value != 0.0f) {
    float rounded = f16ToF32(bits);
    if (nrAbs(rounded) > nrAbs(value)) {
      uint16_t magnitude = (uint16_t)((bits & 0x7fffu) - 1u);
      return (uint16_t)(sign | magnitude);
    }
  }
  return bits;
}

/* Exact half + half as an f16 publication (upstream addF16). */
NR_SM30_FN float addF16(float a, float b) { return roundF16((float)((double)a + (double)b)); }

/* ---------------- E4M3FN ---------------- */

/* Raw decode: NaN code 0x7f/0xff decodes to NaN (upstream numeric.h). */
NR_SM30_FN float e4m3ToF32(uint8_t byte) {
  int sign = (byte & 0x80) ? -1 : 1;
  int exponent = (byte >> 3) & 0xf;
  int mantissa = byte & 0x7;
  if (exponent == 0) return sign * (float)mantissa * (1.0f / 512.0f);
  if (exponent == 0xf && mantissa == 0x7) return std::nanf("");
  return sign * (1.0f + mantissa / 8.0f) * std::ldexp(1.0f, exponent - 7);
}

/* Published decode (the observed browser decode table, E4DE): the two NaN
 * codes publish as SIGNED zeros (the sign bit survives), every other code
 * decodes exactly. The GEMM operand decode uses the model-load substitution
 * (NaN code -> +0, decodeE4Gemm in f13.cuh), which is the reference's rule. */
NR_SM30_FN float e4m3ToF32Published(uint8_t byte) {
  if ((byte & 0x7fu) == 0x7fu) return f32FromBits((uint32_t)(byte & 0x80u) << 24);
  return e4m3ToF32(byte);
}

/* Already-rounded half -> E4M3FN code: RNE, finite saturation at 448
 * (code 0x7e), NaN -> +0, sign of zero survives (-0 -> 0x80). */
NR_SM30_FN uint8_t e4m3FromF16Bits(uint16_t half) {
  bool isNaN = (half & 0x7c00u) == 0x7c00u && (half & 0x03ffu) != 0;
  if (isNaN) return 0;
  if ((half & 0x7fffu) == 0) return (uint8_t)((half >> 8) & 0x80u);
  uint32_t negative = (half & 0x8000u) ? 0x80u : 0u;
  uint32_t exponent = (half >> 10) & 0x1fu;
  uint32_t mantissa = half & 0x3ffu;
  auto shiftRne = [](uint32_t value, uint32_t shift) {
    uint32_t quotient = value >> shift;
    uint32_t remainder = value & ((1u << shift) - 1u);
    uint32_t halfway = 1u << (shift - 1u);
    return quotient + ((remainder > halfway || (remainder == halfway && (quotient & 1u))) ? 1u : 0u);
  };
  uint32_t code;
  if (exponent == 31u) {
    code = 0x7eu;
  } else if (exponent <= 8u) {
    uint32_t significand = exponent == 0u ? mantissa : 1024u + mantissa;
    uint32_t shift = exponent == 0u ? 15u : 16u - exponent;
    code = shiftRne(significand, shift);
    if (code > 8u) code = 8u;
  } else {
    uint32_t e4Exponent = exponent - 8u;
    uint32_t e4Mantissa = shiftRne(mantissa, 7u);
    if (e4Mantissa == 8u) { e4Mantissa = 0u; e4Exponent += 1u; }
    code = (e4Exponent > 15u || (e4Exponent == 15u && e4Mantissa > 6u))
               ? 0x7eu
               : ((e4Exponent << 3) | e4Mantissa);
  }
  return (uint8_t)(negative | code);
}

/* The canonical publication grid as a value: round to half first, then to
 * E4M3 from the half, then decode. For every half-valued input (the only kind
 * the network publishes) this equals the direct-grid helper in upstream
 * reference.cpp fp8Domain, including NaN -> +0 and signed zero. */
NR_SM30_FN float fp8Domain(float value) {
  return e4m3ToF32(e4m3FromF16Bits(f16Bits(value)));
}

/* browser-compat-v1 publications. The pinned browser behaviour distinguishes
 * two E4 conversions, both pinned bit-for-bit by checked-in fixtures:
 *
 *  - GEMM outputs (f13-integer-gemm fixtures, regenerable oracle): nearest
 *    E4M3FN grid point from the FP32 value, midpoint ties resolved to the
 *    even code, the sign survives a zero result (a tiny negative publishes
 *    as 0x80), NaN and exact zeros publish as +0.
 *  - SiLU outputs (observed browser table): the FP32 product is first
 *    converted to binary16 with saturating round-toward-zero, and THAT half
 *    is encoded with midpoint ties resolved away from zero; an input half of
 *    -0 publishes as +0 (code 0x00).
 */
NR_SM30_FN uint8_t e4m3CodeNearestBrowser(float value) {
  if (nrIsNan(value)) return 0;
  uint32_t sign = (f32Bits(value) & 0x80000000u) ? 0x80u : 0u;
  float magnitude = nrMin(nrAbs(value), 448.0f);
  if (magnitude == 0.0f) return 0;  /* exact +-0 publishes +0 */
  float quantized;
  if (magnitude < 0.015625f) {
    quantized = std::nearbyint(magnitude * 512.0f) / 512.0f;
  } else {
    uint32_t bits = f32Bits(magnitude);
    int binade = (int)((bits >> 23) & 0xffu) - 127;  /* exact floor(log2) */
    float step = std::ldexp(1.0f, binade - 3);
    quantized = nrMin(std::nearbyint(magnitude / step) * step, 448.0f);
  }
  uint8_t code = e4m3FromF16Bits(f16Bits(quantized));
  if (quantized == 0.0f) return (uint8_t)(sign | 0x00u);  /* sign survives */
  return (uint8_t)(sign ? (code | 0x80u) : code);
}

/* Tie-away-from-zero RNE encoder over half patterns, with -0 -> +0. */
NR_SM30_FN uint8_t e4m3CodeTieAwayFromHalf(uint16_t half) {
  bool isNaN = (half & 0x7c00u) == 0x7c00u && (half & 0x03ffu) != 0;
  if (isNaN) return 0;
  if ((half & 0x7fffu) == 0) return 0;  /* observed: -0 publishes +0 here */
  uint32_t negative = (half & 0x8000u) ? 0x80u : 0u;
  uint32_t exponent = (half >> 10) & 0x1fu;
  uint32_t mantissa = half & 0x3ffu;
  auto shiftTieAway = [](uint32_t value, uint32_t shift) {
    uint32_t quotient = value >> shift;
    uint32_t remainder = value & ((1u << shift) - 1u);
    uint32_t halfway = 1u << (shift - 1u);
    return quotient + ((remainder >= halfway && (value != 0u)) ? 1u : 0u);
  };
  uint32_t code;
  if (exponent == 31u) {
    code = 0x7eu;
  } else if (exponent <= 8u) {
    uint32_t significand = exponent == 0u ? mantissa : 1024u + mantissa;
    uint32_t shift = exponent == 0u ? 15u : 16u - exponent;
    code = shiftTieAway(significand, shift);
    if (code > 8u) code = 8u;
  } else {
    uint32_t e4Exponent = exponent - 8u;
    uint32_t e4Mantissa = shiftTieAway(mantissa, 7u);
    if (e4Mantissa == 8u) { e4Mantissa = 0u; e4Exponent += 1u; }
    code = (e4Exponent > 15u || (e4Exponent == 15u && e4Mantissa > 6u))
               ? 0x7eu
               : ((e4Exponent << 3) | e4Mantissa);
  }
  return (uint8_t)(negative | code);
}

/* The SiLU-path browser publication from the raw FP32 product. */
NR_SM30_FN uint8_t e4m3CodeSiluBrowser(float raw) {
  return e4m3CodeTieAwayFromHalf(halfRtzBits(raw));
}

/* ---------------- cubic SiLU ---------------- */

/* Raw cubic SiLU chain of the CANONICAL contract: five operations, each
 * rounded once to half (clamp-rounded, |.|, fma, fma, final multiply rounded).
 * The two fma steps are explicit so no compiler contraction can change bits.
 * A 65536-entry f16->f16 table is equivalent (that is the form the GLSL
 * kernels use). */
NR_SM30_FN float mpCubicSilu(float value) {
  /* std::min/std::max (comparison semantics) on purpose: they match the
   * vendored reference exactly, including NaN propagation in the degenerate
   * domain the fixtures do not pin. */
  float clamped = nrMin(nrMax(value, -4.0f), 4.0f);
  float bounded = roundF16(clamped);
  float absolute = roundF16(nrAbs(bounded));
  float inner = roundF16(fmaf(-0.055908203125f, absolute, 0.447265625f));
  float polynomial = roundF16(fmaf(bounded, inner, 0.89453125f));
  return roundF16(value * polynomial);
}

/* Raw cubic SiLU chain of the browser-compat-v1 contract: the clamp is
 * rounded to half, then the inner and polynomial operations run as FP32 fma
 * WITHOUT intermediate half publications, and the final FP32 product is
 * returned unrounded - the caller publishes it with the saturating RTZ half
 * conversion or the direct E4 quantizer. Pinned bit-for-bit by
 * tests/fixtures/browser-silu-observed.bin. */
NR_SM30_FN float mpCubicSiluBrowserRaw(float value) {
  float clamped = nrMin(nrMax(value, -4.0f), 4.0f);
  float bounded = roundF16(clamped);
  float inner = fmaf(-0.055908203125f, nrAbs(bounded), 0.447265625f);
  float polynomial = fmaf(bounded, inner, 0.89453125f);
  return value * polynomial;
}

/* ---------------- attention exponential ---------------- */

/* expWeight: fma(score, 0.044921875, 1.30078125) rounded to half, clamped to
 * [1.03125, 1.5693359375], then the f16 bit pattern is shifted left 5 with
 * the 0x8000 carry-in: an exact multiplication by 32 on the exponent/mantissa
 * field, i.e. affine^(32) * 2 on the value grid. No max subtraction: the
 * clamp is what keeps the exponentials in range. */
NR_SM30_FN float expWeight(float score) {
  float fusedAffine = roundF16(fmaf(score, 0.044921875f, 1.30078125f));
  float affine = nrMin(nrMax(fusedAffine, 1.03125f), 1.5693359375f);
  uint32_t bits = f16Bits(affine);
  uint32_t exponentialBits = ((bits << 5) + 0x8000u) & 0xffffu;
  return f16ToF32((uint16_t)exponentialBits);
}

/* ViT exponential (browser numerics vitExpWeight transcription): different
 * affine pair, clamp and shift; used only by the ViT route. */
NR_SM30_FN float vitExpWeight(float score) {
  float fusedAffine = roundF16(fmaf(score, 0.08953857421875f, 1.708984375f));
  float affine = nrMin(nrMax(fusedAffine, 1.439453125f), 1.9775390625f);
  uint32_t bits = f16Bits(affine);
  uint32_t exponentialBits = ((bits << 4) + 0x4000u) & 0xffffu;
  return f16ToF32((uint16_t)exponentialBits);
}

/* ---------------- exponent helpers for the F13 chains ---------------- */

/* Mathematical floor(log2(|value|)) for normal f32, clamped to `minimum`. */
NR_SM30_FN int normalExponent(float value) {
  uint32_t bits = f32Bits(nrAbs(value));
  return (int)((bits >> 23) & 0xffu) - 127;
}
NR_SM30_FN int e4m3Exponent(float value) {
  int e = normalExponent(value);
  return e < -6 ? -6 : e;
}
NR_SM30_FN int f16Exponent(float value) {
  int e = normalExponent(value);
  return e < -14 ? -14 : e;
}

}  // namespace nrsm30

#endif /* NR_SM30_NUM_CORE_H */
