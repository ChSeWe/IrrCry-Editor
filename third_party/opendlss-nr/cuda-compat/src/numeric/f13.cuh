/* F13 / F24 fixed-point accumulation chains, reproduced on SM30 FP32 hardware.
 *
 * The upstream tensor-core GEMMs accumulate in "groups of 16 products with a
 * shared exponent and 13 fractional bits" (F13, the FP8/E4M3 m16n8k32 chain)
 * and "groups of 8 products with 24 fractional bits" (F24, the f16 m16n8k16
 * chain). docs/numerics.md specifies both, and src/reference.cpp implements
 * them on the CPU using a double accumulator. Every product term is an exact
 * dyadic rational in int64 range, so the same chains can be evaluated with
 * exact integer accumulation - which is what this header does, because
 * consumer Kepler runs FP64 at 1/24 rate and the integer form removes any
 * question of double-rounding differences between host and device.
 *
 * Two contracts coexist, selected at compile time by template parameter:
 *  - NR_SM30_CONTRACT_CANONICAL: the upstream contract. Each group's result
 *    is published through roundF16 (RNE), partition partial sums are folded
 *    with roundF16, and the residual seed is rounded to half once.
 *  - NR_SM30_CONTRACT_BROWSER_V1: the observed pinned-browser behaviour
 *    (upstream PR #6, browser-compat-v1). Groups accumulate in plain FP32
 *    between rounds, partition partials fold in FP32, the seed is used as-is,
 *    and the final publication converts RTZ onto the grid directly.
 *
 * The per-group integer core is shared; the contracts differ only in where
 * roundF16 calls sit. Host tests prove bit-exactness of the integer core
 * against the double reference, and of both contracts against their
 * respective checked-in fixtures.
 */
#ifndef NR_SM30_F13_H
#define NR_SM30_F13_H

#include "num_core.cuh"

#include <cmath>
#include <cstdint>

namespace nrsm30 {

/* 2^-13 as a double, the F13 grid unit.
 *
 * Keep this as an inline host/device function instead of a namespace-scope
 * variable. CUDA 10.1 treats an ordinary namespace-scope const variable as a
 * host object; referring to it from the __host__ __device__ reference path
 * therefore fails during the device pass. Returning the literal lets NVCC
 * fold it into the instruction stream and requires no device-side storage.
 */
NR_SM30_FN double f13Unit() { return 0.0001220703125; }

/* Exact signed fixed-point -> IEEE half (upstream reference.cpp fixedToF16). */
NR_SM30_FN float fixedToF16(int64_t fixedSum, int binaryExponent) {
  if (fixedSum == 0) return 0.0f;
  bool negative = fixedSum < 0;
  /* Negate in the unsigned domain: -INT64_MIN is UB in signed arithmetic and the
     upstream boundary fixtures include it. Two's-complement negation yields the
     same low-32-bit magnitude the reference implementation produces. */
  uint32_t magnitude = (uint32_t)(negative ? ~(uint64_t)fixedSum + 1u : (uint64_t)fixedSum);
  uint32_t msb = 31u;
  while (msb > 0 && !(magnitude & (1u << msb))) msb -= 1;  /* portable CLZ */
  int valueExponent = (int)msb + binaryExponent;
  uint32_t halfBits = negative ? 0x8000u : 0u;
  auto roundShiftRightEven = [](uint32_t value, uint32_t shift) {
    if (shift == 0) return value;
    if (shift > 31) return 0u;
    uint32_t truncated = value >> shift;
    uint32_t remainder = value & ((1u << shift) - 1u);
    uint32_t halfway = 1u << (shift - 1u);
    return truncated + ((remainder > halfway || (remainder == halfway && (truncated & 1u))) ? 1u : 0u);
  };
  if (valueExponent >= -14) {
    uint32_t significand = msb > 10 ? roundShiftRightEven(magnitude, msb - 10)
                                    : magnitude << (10 - msb);
    if (significand >= 2048u) { significand = 1024u; valueExponent += 1; }
    if (valueExponent >= 16) {
      halfBits |= 0x7c00u;
    } else {
      halfBits |= (uint32_t)(valueExponent + 15) << 10;
      halfBits |= significand - 1024u;
    }
  } else {
    int subnormalScale = binaryExponent + 24;
    uint32_t mantissa = subnormalScale >= 0 ? magnitude << subnormalScale
                                            : roundShiftRightEven(magnitude, (uint32_t)(-subnormalScale));
    halfBits |= mantissa > 1024u ? 1024u : mantissa;
  }
  return f16ToF32((uint16_t)halfBits);
}

/* The double-accumulator reference twin, literal port of upstream
 * reference.cpp adaFp8Fdpa16 (including its final roundF16). Used as an
 * independent oracle in host tests, not by the kernels. */
NR_SM30_FN float adaFp8Fdpa16Ref(const float* a, const float* b, int count, float accumulator) {
  if (std::isinf(accumulator) || std::isnan(accumulator)) return accumulator;
  int maximumExponent = -21;
  if (accumulator != 0.0f) maximumExponent = f16Exponent(accumulator);
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int e = e4m3Exponent(a[i]) + e4m3Exponent(b[i]);
      if (e > maximumExponent) maximumExponent = e;
    }
  }
  double fused = 0.0;
  if (accumulator != 0.0f) {
    int exponent = f16Exponent(accumulator);
    float significand = accumulator * std::ldexp(1.0f, -exponent);
    fused += std::trunc(significand * std::ldexp(1.0f, exponent - maximumExponent + 13)) * f13Unit();
  }
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int ea = e4m3Exponent(a[i]), eb = e4m3Exponent(b[i]);
      float sa = a[i] * std::ldexp(1.0f, -ea);
      float sb = b[i] * std::ldexp(1.0f, -eb);
      fused += std::trunc(sa * sb * std::ldexp(1.0f, ea + eb - maximumExponent + 13)) * f13Unit();
    }
  }
  return roundF16((float)(fused * std::ldexp(1.0, maximumExponent)));
}

/* One F13 group: `count` products (normally 16) of already-decoded values plus
 * an incoming half accumulator, shared exponent, integer truncation on the
 * 2^-13 grid. Returns the RAW group sum as f32 (no publication rounding);
 * callers publish according to their contract. This is the int64 twin of
 * upstream adaFp8Fdpa16's double accumulation; bit-equality of the two is a
 * host test (tests/test_f13_host). */
NR_SM30_FN float f13GroupRaw(const float* a, const float* b, int count, float accumulator) {
  if (std::isinf(accumulator) || std::isnan(accumulator)) return accumulator;
  for (int i = 0; i < count; ++i) {
    if (std::isnan(a[i]) || std::isnan(b[i])) {
      /* NaN operands are outside the network's domain (weights substitute the
       * NaN code at load, activations publish through the E4 grid), but the
       * reference propagates them through its double accumulator. Keep the
       * degenerate case faithful by taking the double path. */
      return roundF16(adaFp8Fdpa16Ref(a, b, count, accumulator));
    }
  }
  int maximumExponent = -21;
  if (accumulator != 0.0f) maximumExponent = f16Exponent(accumulator);
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int e = e4m3Exponent(a[i]) + e4m3Exponent(b[i]);
      if (e > maximumExponent) maximumExponent = e;
    }
  }
  int64_t fixedSum = 0;
  if (accumulator != 0.0f) {
    int exponent = f16Exponent(accumulator);
    float significand = accumulator * std::ldexp(1.0f, -exponent);
    double scaled = (double)significand * std::ldexp(1.0, exponent - maximumExponent + 13);
    fixedSum += (int64_t)std::trunc(scaled);
  }
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int ea = e4m3Exponent(a[i]), eb = e4m3Exponent(b[i]);
      float sa = a[i] * std::ldexp(1.0f, -ea);
      float sb = b[i] * std::ldexp(1.0f, -eb);
      double scaled = (double)sa * (double)sb * std::ldexp(1.0, ea + eb - maximumExponent + 13);
      fixedSum += (int64_t)std::trunc(scaled);
    }
  }
  /* |fixedSum| is bounded by the f16 publication range (<= 477184 units, see
   * docs/arithmetic.md), so the f32 conversion is exact and identical to the
   * reference's double path. */
  return std::ldexp((float)fixedSum, maximumExponent - 13);
}

/* Canonical one-group step (integer core + RNE half publication). */
NR_SM30_FN float f13GroupCanonical(const float* a, const float* b, int count, float accumulator) {
  return roundF16(f13GroupRaw(a, b, count, accumulator));
}

/* One F24 group (f16 m16n8k16 half step): 8 products, exact integer
 * accumulation, integer->half publication (upstream adaF16Fdpa8). */
NR_SM30_FN float adaF16Fdpa8(const float* a, const float* b, int count, float accumulator) {
  int maximumExponent = -21;
  if (accumulator != 0.0f) maximumExponent = f16Exponent(accumulator);
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int e = f16Exponent(a[i]) + f16Exponent(b[i]);
      if (e > maximumExponent) maximumExponent = e;
    }
  }
  int64_t fixedSum = 0;
  if (accumulator != 0.0f) {
    int exponent = f16Exponent(accumulator);
    float significand = accumulator * std::ldexp(1.0f, -exponent);
    fixedSum = (int64_t)((uint64_t)fixedSum + (uint64_t)(int64_t)std::trunc((double)significand * std::ldexp(1.0, exponent - maximumExponent + 24)));
  }
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int ea = f16Exponent(a[i]), eb = f16Exponent(b[i]);
      float sa = a[i] * std::ldexp(1.0f, -ea);
      float sb = b[i] * std::ldexp(1.0f, -eb);
      fixedSum = (int64_t)((uint64_t)fixedSum + (uint64_t)(int64_t)std::trunc((double)sa * (double)sb * std::ldexp(1.0, ea + eb - maximumExponent + 24)));
    }
  }
  return fixedToF16(fixedSum, maximumExponent - 24);
}

/* Decode one E4M3 code the way the GEMM consumes it: the model's NaN-code
 * replacement (0x7f/0xff -> 0) happens at weight load; this decoder only
 * handles the remaining codes exactly. Kept identical to the reference's. */
NR_SM30_FN float decodeE4Gemm(uint8_t code) {
  return (code & 0x7fu) == 0x7fu ? 0.0f : e4m3ToF32(code);
}

/* Full FP8 GEMM output element with the literal accumulation contract.
 * aRow: E4 codes of one activation row in NATURAL channel order [K].
 * wMatrix: E4 codes of the plain pre-swizzled weight matrix [K][N]
 *          (K rows already permuted by the inverse chained index at load).
 * Contract selects the rounding placement; see the header comment.
 * K must be a multiple of 16 (the group size); the final 32-chunk may be a
 * single 16-group when K % 32 == 16, which the network never produces but
 * the fixture corpus exercises.
 *
 * Device retune (bit-exact): when K is a multiple of 32 the hot path spells
 * both 16-product groups with compile-time counts - fixed-bound decode loops
 * (NR_SM30_UNROLL) and literal 16s in the group calls. After inlining, every
 * scratch index is constant, so nvcc keeps a[]/b[] in registers instead of
 * dynamic-indexed local memory (the classic sm_30 performance cliff). The
 * rare K % 32 == 16 tail keeps the dynamic path; group order, partition
 * boundaries and every rounding step are untouched in both paths. */
template <int Contract>
NR_SM30_FN float gemmFp8Element(const uint8_t* aRow, const uint8_t* wMatrix, uint32_t K,
                                uint32_t Nmatrix, uint32_t column, float initial, int partition) {
  float sums = Contract == NR_SM30_CONTRACT_CANONICAL ? roundF16(initial) : initial;
  float partitionSums = 0.0f;
  if ((K & 31u) == 0u) {
    /* Hot path: every 32-chunk carries exactly two full 16-product groups. */
    float a0[16], b0[16], a1[16], b1[16];
    for (uint32_t kb = 0; kb < K; kb += 32) {
      NR_SM30_UNROLL
      for (uint32_t k = 0; k < 16u; ++k) {
        a0[k] = decodeE4Gemm(aRow[kb + k]);
        b0[k] = decodeE4Gemm(wMatrix[(size_t)(kb + k) * Nmatrix + column]);
        a1[k] = decodeE4Gemm(aRow[kb + 16u + k]);
        b1[k] = decodeE4Gemm(wMatrix[(size_t)(kb + 16u + k) * Nmatrix + column]);
      }
      if (Contract == NR_SM30_CONTRACT_CANONICAL) {
        sums = f13GroupCanonical(a0, b0, 16, sums);
        sums = f13GroupCanonical(a1, b1, 16, sums);
      } else {
        sums = f13GroupRaw(a0, b0, 16, sums);
        sums = f13GroupRaw(a1, b1, 16, sums);
      }
      if (partition && (((kb + 32u) % (uint32_t)partition) == 0 || kb + 32u >= K)) {
        if (Contract == NR_SM30_CONTRACT_CANONICAL) {
          partitionSums = kb < (uint32_t)partition ? sums : roundF16(partitionSums + sums);
        } else {
          partitionSums = kb < (uint32_t)partition ? sums : partitionSums + sums;
        }
        sums = 0.0f;
      }
    }
    return partition ? partitionSums : sums;
  }
  /* General path: the rare K % 32 == 16 tail (dynamic chunk), unchanged. */
  float a[32], b[32];
  for (uint32_t kb = 0; kb < K; kb += 32) {
    uint32_t chunk = K - kb < 32u ? K - kb : 32u;
    for (uint32_t k = 0; k < chunk; ++k) {
      a[k] = decodeE4Gemm(aRow[kb + k]);
      b[k] = decodeE4Gemm(wMatrix[(size_t)(kb + k) * Nmatrix + column]);
    }
    if (Contract == NR_SM30_CONTRACT_CANONICAL) {
      sums = f13GroupCanonical(a, b, 16, sums);
      if (chunk > 16u) sums = f13GroupCanonical(a + 16, b + 16, chunk - 16u, sums);
    } else {
      sums = f13GroupRaw(a, b, 16, sums);
      if (chunk > 16u) sums = f13GroupRaw(a + 16, b + 16, chunk - 16u, sums);
    }
    if (partition && (((kb + chunk) % (uint32_t)partition) == 0 || kb + chunk >= K)) {
      if (Contract == NR_SM30_CONTRACT_CANONICAL) {
        partitionSums = kb < (uint32_t)partition ? sums : roundF16(partitionSums + sums);
      } else {
        partitionSums = kb < (uint32_t)partition ? sums : partitionSums + sums;
      }
      sums = 0.0f;
    }
  }
  return partition ? partitionSums : sums;
}

/* Final publication of a GEMM element according to the contract. */
template <int Contract>
NR_SM30_FN uint16_t publishGemm(float value) {
  if (Contract == NR_SM30_CONTRACT_CANONICAL) {
    return e4m3FromF16Bits(f16Bits(value));  /* value is already half-rounded */
  }
  return e4m3CodeNearestBrowser(value);
}

/* Full f16 GEMM output element (upstream gemmF16Element): F24 chain over
 * 8-product groups. aRow holds f32 activations (each rounded to half on
 * consumption, as the reference does); wMatrix holds plain [K][N] half codes. */
NR_SM30_FN float gemmF16Element(const float* aRow, const uint16_t* wMatrix, uint32_t K,
                                uint32_t Nmatrix, uint32_t column) {
  float value = 0.0f;
  float a[8], b[8];
  for (uint32_t base = 0; base < K; base += 8) {
    for (uint32_t i = 0; i < 8; ++i) {
      a[i] = roundF16(aRow[base + i]);
      b[i] = f16ToF32(wMatrix[(size_t)(base + i) * Nmatrix + column]);
    }
    value = adaF16Fdpa8(a, b, 8, value);
  }
  return value;
}

}  // namespace nrsm30

#endif /* NR_SM30_F13_H */
