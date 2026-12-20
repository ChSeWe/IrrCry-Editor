/* Host tests: the packed-fragment layout index functions.
 *  - chained input permutation invertibility (all residues mod 64 + a sweep)
 *  - packedWeightIndex round-trip: the byte layout must be a bijection over
 *    each (kTile, nTile) window (exercised via a canonical generation sweep)
 *  - packedF16WeightIndex round-trips for both degenerate tilings
 *  - tiledToken / inverseTiledToken round-trip
 *  - fp8PlainMatrix: NaN-code substitution and inverse-swizzle property
 *    (plain row j must equal packed byte at inversePackedInputIndex(j))
 */
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "../src/model/model_layout.h"
#include "test_main.h"

using namespace nrsm30;

namespace nrtest {

bool runLayout() {
  Reporter reporter;
  reporter.suite = "layout.host";
  g_reporter = &reporter;

  /* 1: permutation invertibility on a wide sweep. */
  for (uint32_t k = 0; k < 4096; ++k) {
    NR_CHECK(inversePackedInputIndex(packedInputIndex(k)) == k);
    NR_CHECK(packedInputIndex(inversePackedInputIndex(k)) == k);
    /* the permutation maps each 16-group onto itself */
    NR_CHECK((packedInputIndex(k) & ~15u) == (k & ~15u));
  }

  /* 2: packedWeightIndex is a bijection over its window: generate every
   * (k, n) of a 32x128 window and require distinct byte offsets in range. */
  {
    const uint32_t K = 32, N = 128;
    std::set<uint32_t> offsets;
    for (uint32_t k = 0; k < K; ++k)
      for (uint32_t n = 0; n < N; ++n) offsets.insert(packedWeightIndex(k, n, N));
    NR_CHECK_MSG(offsets.size() == K * N, "packedWeightIndex must be injective in its window");
    NR_CHECK_MSG(*offsets.begin() == 0 && *offsets.rbegin() == K * N - 1,
                 "packedWeightIndex must cover the window exactly");
  }

  /* 3: f16 fragment index round-trips for both degenerate tilings. */
  {
    /* one k tile, two n tiles (16 -> 32 adapter) */
    std::set<uint32_t> offsets;
    for (uint32_t k = 0; k < 16; ++k)
      for (uint32_t n = 0; n < 32; ++n) offsets.insert(packedF16WeightIndex(k, n, 32));
    NR_CHECK_MSG(offsets.size() == 16 * 32, "adapter f16 tiling must be injective");
    /* two k tiles, one n tile (32 -> 4 head, padded to 16 columns) */
    offsets.clear();
    for (uint32_t k = 0; k < 32; ++k)
      for (uint32_t n = 0; n < 16; ++n) offsets.insert(packedF16WeightIndex(k, n, 16));
    NR_CHECK_MSG(offsets.size() == 32 * 16, "head f16 tiling must be injective");
  }

  /* 4: token tiling round-trip. */
  for (uint32_t t = 0; t < 64; ++t) NR_CHECK(inverseTiledToken(tiledToken(t)) == t);

  /* 5: fp8PlainMatrix with swizzle: row j of the plain matrix must equal the
   * packed byte at row inversePackedInputIndex(j). */
  {
    const uint32_t K = 64, N = 16;
    std::vector<uint8_t> packed(K * N);
    for (uint32_t i = 0; i < K * N; ++i) {
      uint8_t byte = (uint8_t)(i * 7 + 1);
      if ((byte & 0x7fu) == 0x7fu) byte = 0x3cu;  /* keep NaN codes out */
      packed[i] = byte;
    }
    ByteSpan span{packed.data(), (uint32_t)packed.size()};
    ModelLayoutStats stats;
    std::vector<uint8_t> plain = fp8PlainMatrix(span, 0, K, N, true, stats);
    NR_CHECK_MSG(stats.nanWeightsReplaced == 0, "no NaN codes were planted");
    for (uint32_t j = 0; j < K; ++j)
      for (uint32_t n = 0; n < N; ++n)
        if (plain[(size_t)j * N + n] != packed[packedWeightIndex(inversePackedInputIndex(j), n, N)]) {
          NR_CHECK_MSG(false, "plain row j must equal packed at inversePackedInputIndex(j)");
          j = K;
          break;
        }
    /* NaN substitution: plant a 0xff code and require 0 in the plain matrix. */
    packed[packedWeightIndex(3, 5, N)] = 0xff;
    ModelLayoutStats stats2;
    std::vector<uint8_t> plain2 = fp8PlainMatrix(span, 0, K, N, true, stats2);
    NR_CHECK_MSG(stats2.nanWeightsReplaced == 1, "exactly one NaN code must be substituted");
    /* the planted packed byte sits at packed row 3; the plain matrix stores it
     * at the row the chained permutation sends it to */
    NR_CHECK_MSG(plain2[(size_t)packedInputIndex(3) * N + 5] == 0,
                 "NaN code must decode to 0 at load");
  }

  /* 6: f16PlainMatrix degenerates match the fragment indices. */
  {
    /* adapter shape: K=16, N=32; plant recognizable halves */
    std::vector<uint8_t> bytes(1024);
    for (uint32_t i = 0; i < 512; ++i) {
      bytes[i * 2] = (uint8_t)(i & 0xff);
      bytes[i * 2 + 1] = (uint8_t)(i >> 8);
    }
    ByteSpan span{bytes.data(), 1024};
    uint32_t paddedN = 0;
    std::vector<uint16_t> plain = f16PlainMatrix(span, 0, 16, 32, paddedN);
    NR_CHECK_MSG(paddedN == 32, "adapter paddedN must be 32");
    for (uint32_t k = 0; k < 16; ++k)
      for (uint32_t n = 0; n < 32; ++n)
        if (plain[(size_t)k * 32 + n] != (uint16_t)(packedF16WeightIndex(k, n, 32) & 0xffff)) {
          /* the plain value must be the half stored at the fragment index */
          uint32_t halfIndex = packedF16WeightIndex(k, n, 32);
          NR_CHECK_MSG(plain[(size_t)k * 32 + n] == (uint16_t)(bytes[halfIndex * 2] |
                                                               (bytes[halfIndex * 2 + 1] << 8)),
                       "f16PlainMatrix must follow the fragment layout");
          k = 16;
          break;
        }
  }

  g_reporter = nullptr;
  return reporter.finish();
}

}  // namespace nrtest
