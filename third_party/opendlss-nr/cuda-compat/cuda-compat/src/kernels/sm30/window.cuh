/* Window attention arithmetic, portable form.
 *
 * Ported from upstream src/reference.cpp windowNormalizeRef / windowAttendRef
 * (see numerics.md "Where the half roundings are" and "The softmax"): every
 * publication point and the exact reduction tree are part of the contract.
 * The functions here are single-token semantics usable on host and device;
 * the device kernel (kernels/sm30/window_sm30.cu) stages the window tile in
 * shared memory and calls into them per thread. The upstream oracle
 * (upstream_oracle.cpp) keeps its own packed-fragment path, which the tests
 * use as the independent ruler.
 *
 * Differences from the oracle are access-pattern only:
 *  - QKV arrives as E4M3 codes (decoded here with the load-time NaN->0 rule,
 *    identical to the oracle's decoded-float input);
 *  - the attention prior arrives pre-re-laid-out as [64 natural query]
 *    [64 physical key] half codes (model_layout.h relativePrior), where the
 *    oracle walks the packed 16x16 fragment tiles itself.
 */
#ifndef NR_SM30_WINDOW_CUH
#define NR_SM30_WINDOW_CUH

#include "../../numeric/f13.cuh"
#include "../../model/model_layout.h"

#include <cmath>

namespace nrsm30 {

/* Host/device helpers for the exact physical-order reduction tree. Keeping
 * these as named functions (rather than captured lambdas inside a
 * __host__ __device__ function) is required by CUDA 10.1's device compiler. */
NR_SM30_FN float windowPhysicalScore(const float* scores, uint32_t physicalIndex) {
  return scores[inverseTiledToken(physicalIndex)];
}

NR_SM30_FN float windowPairSum(const float* scores, uint32_t pairIndex, uint32_t parity) {
  const uint32_t key = pairIndex * 2 + parity;
  const float b01 = addF16(windowPhysicalScore(scores, key),
                           windowPhysicalScore(scores, key + 8));
  const float b23 = addF16(windowPhysicalScore(scores, key + 16),
                           windowPhysicalScore(scores, key + 24));
  const float b45 = addF16(windowPhysicalScore(scores, key + 32),
                           windowPhysicalScore(scores, key + 40));
  const float b67 = addF16(windowPhysicalScore(scores, key + 48),
                           windowPhysicalScore(scores, key + 56));
  return addF16(addF16(addF16(b01, b23), b45), b67);
}

/* Normalized Q|K|V (E4M3 codes as floats) for one token/head from raw half
 * QKV. Identical publications to the oracle's windowNormalizeRef. */
NR_SM30_FN void windowNormalize(const float* qkvRow /*channels*3*/, uint32_t head, float scale,
                                float* out /*96*/) {
  const float* q = qkvRow + head * 96;
  const float* k = q + 32;
  const float* v = q + 64;
  auto normOf = [](const float* x) {
    float r[16];
    for (int c = 0; c < 16; ++c) {
      float highSquare = roundF16(x[c + 16] * x[c + 16]);
      r[c] = roundF16((float)((double)x[c] * (double)x[c] + (double)highSquare));  // exact half fma
    }
    for (int stride = 8; stride > 0; stride >>= 1)
      for (int c = 0; c < stride; ++c) r[c] = addF16(r[c], r[c + stride]);
    return roundF16(1.0f / std::sqrt(r[0]));
  };
  float qNorm = normOf(q), kNorm = normOf(k);
  float scaleHalf = roundF16(scale);
  for (int c = 0; c < 32; ++c) {
    out[c] = fp8Domain(roundF16(roundF16(q[c] * qNorm) * scaleHalf));
    out[32 + c] = fp8Domain(roundF16(k[c] * kNorm));
    out[64 + c] = fp8Domain(v[c]);
  }
}

/* One query row of window attention. Inputs:
 *   q          - this query's 32 normalized values (E4M3-decoded floats)
 *   keys       - 64 x 32 staged key values (physical key order), 0 for OOB
 *   values     - 64 x 32 staged value values (physical key order)
 *   prior      - 64x64 half codes, [natural query][physical key]
 *   queryLocal - this query's index in the window (row-major)
 * Returns the 32 attended E4M3 codes. The softmax reduction follows the
 * documented physical-order tree exactly; the value accumulation chains four
 * 16-product F13 groups in group order. */
NR_SM30_FN void windowQueryAttend(const float* q, const float* keys, const float* values,
                                  const uint16_t* prior, uint32_t queryLocal, uint8_t* out) {
  float scores[64];
  for (uint32_t keyLocal = 0; keyLocal < 64; ++keyLocal) {
    /* prior is [natural query][physical key]; scores are indexed by the
     * natural key here, so translate through the physical tiling. */
    float priorValue = f16ToF32(prior[(size_t)queryLocal * 64 + tiledToken(keyLocal)]);
    float score = f13GroupCanonical(q, keys + (size_t)keyLocal * 32, 16, priorValue);
    score = f13GroupCanonical(q + 16, keys + (size_t)keyLocal * 32 + 16, 16, score);
    scores[keyLocal] = expWeight(roundF16(score));
  }
  const float even = addF16(
      addF16(addF16(windowPairSum(scores, 0, 0), windowPairSum(scores, 1, 0)),
             windowPairSum(scores, 2, 0)),
      windowPairSum(scores, 3, 0));
  const float odd = addF16(
      addF16(addF16(windowPairSum(scores, 0, 1), windowPairSum(scores, 1, 1)),
             windowPairSum(scores, 2, 1)),
      windowPairSum(scores, 3, 1));
  float total = addF16(even, odd);
  float reciprocal = roundF16(1.0f / total);
  for (uint32_t key = 0; key < 64; ++key) scores[key] = fp8Domain(roundF16(scores[key] * reciprocal));
  for (int c = 0; c < 32; ++c) {
    float value = 0.0f;
    for (uint32_t group = 0; group < 4; ++group) {
      float w[16], v[16];
      for (uint32_t i = 0; i < 16; ++i) {
        uint32_t keyLocal = inverseTiledToken(group * 16 + i);
        w[i] = scores[keyLocal];
        v[i] = values[(size_t)keyLocal * 32 + c];
      }
      value = f13GroupCanonical(w, v, 16, value);
    }
    /* NaN scores of out-of-field queries never reach here: the caller stages
     * zeros for OOB keys and skips OOB queries entirely. The published code
     * is the canonical E4 grid value. */
    out[c] = e4m3FromF16Bits(f16Bits(value));
  }
}

/* Whole-window convenience (host tests): stages keys/values for one window
 * and head, then runs all 64 queries. normalizedQkv holds E4 codes as
 * [tokens][channels*3]; out receives 64x32 codes with +0 for OOB queries
 * (their rows are zero-padded, matching the upstream kernels' publication of
 * a zero row through the 0*inf cosine normalization). */
NR_SM30_FN void windowAttendCodes(const uint8_t* normalizedQkv, uint32_t width, uint32_t height,
                                  uint32_t channels, uint32_t head, int windowX, int windowY,
                                  const uint16_t* prior, uint8_t* out /*64*32*/) {
  const uint32_t stride3 = channels * 3;
  const uint32_t headBase = head * 96;
  float keys[64 * 32], values[64 * 32];
  for (uint32_t keyLocal = 0; keyLocal < 64; ++keyLocal) {
    int kx = windowX + (int)(keyLocal & 7), ky = windowY + (int)(keyLocal >> 3);
    bool valid = kx >= 0 && ky >= 0 && kx < (int)width && ky < (int)height;
    for (int c = 0; c < 32; ++c) {
      keys[(size_t)keyLocal * 32 + c] =
          valid ? decodeE4Gemm(normalizedQkv[((uint32_t)ky * width + (uint32_t)kx) * stride3 + headBase + 32 + c]) : 0.0f;
      values[(size_t)keyLocal * 32 + c] =
          valid ? decodeE4Gemm(normalizedQkv[((uint32_t)ky * width + (uint32_t)kx) * stride3 + headBase + 64 + c]) : 0.0f;
    }
  }
  for (uint32_t queryLocal = 0; queryLocal < 64; ++queryLocal) {
    int qx = windowX + (int)(queryLocal & 7), qy = windowY + (int)(queryLocal >> 3);
    if (qx < 0 || qy < 0 || qx >= (int)width || qy >= (int)height) {
      for (int c = 0; c < 32; ++c) out[queryLocal * 32 + c] = 0;
      continue;
    }
    float q[32];
    for (int c = 0; c < 32; ++c)
      q[c] = decodeE4Gemm(normalizedQkv[((uint32_t)qy * width + (uint32_t)qx) * stride3 + headBase + c]);
    windowQueryAttend(q, keys, values, prior, queryLocal, out + (size_t)queryLocal * 32);
  }
}

}  // namespace nrsm30

#endif /* NR_SM30_WINDOW_CUH */
