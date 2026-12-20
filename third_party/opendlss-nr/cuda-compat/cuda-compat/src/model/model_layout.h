/* Weight layout: the packed-fragment model format and its host-side re-layout
 * into plain matrices. Ported from upstream src/nr_model.cpp (MIT), with the
 * Vulkan buffer layer removed: the re-layout produces host byte buffers that
 * the runtime uploads verbatim. All index functions are bit-identical to
 * upstream and are exercised by tests/test_layout_host against round-trip and
 * invertibility invariants.
 *
 * Model parsing and buffer re-layout remain host-side. The two arithmetic-only 8x8 window token mapping helpers are also host/device so the window kernel can preserve the same indexing without duplicating the mapping.
 */
#ifndef NR_SM30_MODEL_LAYOUT_H
#define NR_SM30_MODEL_LAYOUT_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace nrsm30 {

/* Native within-32 chained activation index used by every FP8 GEMM A operand
 * (upstream packedInputIndex): within a 32-group, rotate bits 1..3. */
inline uint32_t packedInputIndex(uint32_t k) {
  uint32_t base = k & ~31u;
  uint32_t within = k & 31u;
  uint32_t half = within & 16u;
  uint32_t quarter = within & 15u;
  return base + half + (quarter >> 2) * 2 + (quarter & 1) + (((quarter & 2) != 0) ? 8 : 0);
}

inline uint32_t inversePackedInputIndex(uint32_t k) {
  uint32_t base = k & ~31u;
  uint32_t within = k & 31u;
  return base + (within & 17u) + ((within & 2u) << 1) + ((within & 4u) << 1) + ((within & 8u) >> 2);
}

/* Byte index of weight (k, n) inside a packed FP8 matrix of N columns, as the
 * model file stores it (upstream packedWeightIndex). */
inline uint32_t packedWeightIndex(uint32_t k, uint32_t n, uint32_t outputChannels) {
  uint32_t kTile = k >> 5, kIn = k & 31;
  uint32_t nTile = n >> 7, nIn = n & 127;
  uint32_t nHalf = nIn >> 6, nGroup = (nIn & 63) >> 4, nInGroup = nIn & 15;
  uint32_t lane = ((nInGroup & 7) << 2) | ((kIn & 15) >> 2);
  uint32_t byteInLane = ((nInGroup >> 3) << 3) | ((kIn >> 4) << 2) | (kIn & 3);
  return kTile * outputChannels * 32 + nTile * 4096 + nHalf * 2048 + nGroup * 512 + lane * 16 + byteInLane;
}

/* Half index of an f16 weight inside the packed m16n8k16 fragment layout
 * (upstream packedF16WeightIndex, used by the 16->32 input adapter, the
 * 32->4 head and the attention prior). */
inline uint32_t packedF16WeightIndex(uint32_t inputChannel, uint32_t outputChannel,
                                     uint32_t outputChannels) {
  const uint32_t nTiles = (outputChannels + 15) / 16;
  const uint32_t tile = (inputChannel >> 4) * nTiles + (outputChannel >> 4);
  const uint32_t k = inputChannel & 15, n = outputChannel & 15;
  const uint32_t lane = ((n & 7) << 2) | ((k & 7) >> 1);
  const uint32_t fragment = (k >= 8 ? 2 : 0) + (k & 1);
  return tile * 256 + lane * 8 + ((n >> 3) & 1) * 4 + fragment;
}

/* Natural window token (row-major in the 8x8 window) -> physical token
 * (4x4 tiles of 16), and its inverse. These two arithmetic-only index helpers
 * are shared by the host layout code and the host/device window reference.
 * Do not annotate the surrounding model-loader functions: they use STL types
 * and remain host-only. */
#if defined(__CUDACC__)
#define NR_SM30_MODEL_HD __host__ __device__ inline
#else
#define NR_SM30_MODEL_HD inline
#endif
NR_SM30_MODEL_HD uint32_t tiledToken(uint32_t token) {
  uint32_t x = token & 7, y = token >> 3;
  return (y >> 2) * 32 + (x >> 2) * 16 + (y & 3) * 4 + (x & 3);
}

NR_SM30_MODEL_HD uint32_t inverseTiledToken(uint32_t token) {
  uint32_t tile = token >> 4, within = token & 15;
  uint32_t x = (tile & 1) * 4 + (within & 3);
  uint32_t y = (tile >> 1) * 4 + (within >> 2);
  return y * 8 + x;
}
#undef NR_SM30_MODEL_HD

/* A slice of a stage file: the byte range one tensor record describes. */
struct ByteSpan {
  const uint8_t* bytes = nullptr;
  uint32_t byteLength = 0;
};

struct ModelLayoutStats {
  size_t nanWeightsReplaced = 0;  /* E4M3FN NaN codes substituted with 0 at load */
};

/* Plain E4M3 weights, N-major with K contiguous per output column
 * ([K][Nmatrix] row-major), K rows permuted by the inverse chained index when
 * swizzleK is set (the kernels then read A in natural order). NaN codes are
 * replaced with 0 exactly like upstream Model::fp8MatrixBytes. */
inline std::vector<uint8_t> fp8PlainMatrix(const ByteSpan& tensor, uint32_t byteOffset, uint32_t K,
                                           uint32_t Nmatrix, bool swizzleK,
                                           ModelLayoutStats& stats) {
  if (K % 32 || Nmatrix % 16)
    throw std::runtime_error("FP8 matrix shape must be K%32==0, N%16==0");
  if ((uint64_t)byteOffset + (uint64_t)K * Nmatrix > tensor.byteLength)
    throw std::runtime_error("FP8 matrix exceeds tensor");
  std::vector<uint8_t> plain((size_t)K * Nmatrix);
  for (uint32_t j = 0; j < K; ++j) {
    uint32_t k = swizzleK ? inversePackedInputIndex(j) : j;
    for (uint32_t n = 0; n < Nmatrix; ++n) {
      uint8_t code = tensor.bytes[byteOffset + packedWeightIndex(k, n, Nmatrix)];
      if ((code & 0x7f) == 0x7f) { code = 0; ++stats.nanWeightsReplaced; }
      plain[(size_t)j * Nmatrix + n] = code;
    }
  }
  return plain;
}

/* Plain [K][paddedN] f16 matrix from the packed m16n8k16 fragment layout. */
inline std::vector<uint16_t> f16PlainMatrix(const ByteSpan& tensor, uint32_t byteOffset, uint32_t K,
                                            uint32_t N, uint32_t& paddedN) {
  paddedN = (N + 15) & ~15u;
  if (K % 16) throw std::runtime_error("f16 matrix K must be a multiple of 16");
  std::vector<uint16_t> plain((size_t)K * paddedN, 0);
  for (uint32_t k = 0; k < K; ++k) {
    for (uint32_t n = 0; n < N; ++n) {
      uint32_t halfIndex = packedF16WeightIndex(k, n, N);
      uint64_t byteIndex = (uint64_t)(byteOffset >> 1) * 2 + (uint64_t)halfIndex * 2;
      if (byteIndex + 1 >= tensor.byteLength) throw std::runtime_error("f16 matrix exceeds tensor");
      const uint8_t* p = tensor.bytes + byteIndex;
      plain[(size_t)k * paddedN + n] = (uint16_t)(p[0] | (p[1] << 8));
    }
  }
  return plain;
}

/* Learned 64x64 attention prior per head as f16 [heads][64 natural query]
 * [64 physical key] (upstream Model::relativeBias). */
inline std::vector<uint16_t> relativePrior(const ByteSpan& tensor, uint32_t relativeByteOffset,
                                           uint32_t heads) {
  std::vector<uint16_t> prior((size_t)heads * 64 * 64);
  for (uint32_t head = 0; head < heads; ++head) {
    for (uint32_t query = 0; query < 64; ++query) {
      for (uint32_t physical = 0; physical < 64; ++physical) {
        uint32_t q = tiledToken(query), k = physical;
        uint32_t m = q & 15, n = k & 15;
        uint32_t lane = ((m & 7) << 2) | ((n & 7) >> 1);
        uint32_t fragment = (m >= 8 ? 2 : 0) + (n & 1);
        uint32_t tileOffset = (q >> 4) * 1024 + (k >> 4) * 256;
        uint32_t laneOffset = lane * 8 + (n >> 3) * 4;
        uint32_t halfIndex = tileOffset + laneOffset + fragment;
        uint64_t byteIndex = (uint64_t)relativeByteOffset + (uint64_t)head * 8192 + (uint64_t)halfIndex * 2;
        if (byteIndex + 1 >= tensor.byteLength) throw std::runtime_error("relative bias exceeds tensor");
        prior[((size_t)head * 64 + query) * 64 + physical] =
            (uint16_t)(tensor.bytes[byteIndex] | (tensor.bytes[byteIndex + 1] << 8));
      }
    }
  }
  return prior;
}

/* Exact f16 load of a per-column aux (scale) vector entry (upstream auxHalf),
 * and the f32 head-scale load (upstream auxF32). */
inline uint16_t auxHalf(const ByteSpan& tensor, uint32_t byteOffset, uint32_t column) {
  const uint8_t* p = tensor.bytes + byteOffset + column * 2;
  return (uint16_t)(p[0] | (p[1] << 8));
}

inline float auxF32(const ByteSpan& tensor, uint32_t byteOffset) {
  float value;
  uint32_t bits = (uint32_t)tensor.bytes[byteOffset] | (uint32_t)tensor.bytes[byteOffset + 1] << 8 |
                  (uint32_t)tensor.bytes[byteOffset + 2] << 16 | (uint32_t)tensor.bytes[byteOffset + 3] << 24;
  memcpy(&value, &bits, 4);
  return value;
}

}  // namespace nrsm30

#endif /* NR_SM30_MODEL_LAYOUT_H */
