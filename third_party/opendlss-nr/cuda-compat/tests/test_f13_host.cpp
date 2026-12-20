/* Host tests: the F13/F24 chains.
 *  - f13-integer-groups fixture: 4096 single-group cases (raw FP32 group sum)
 *  - f13-integer-gemm-00..05: multi-group chains with partitions and seeding
 *    (browser-v1 semantics: FP32 between groups, RTZ half, direct E4)
 *  - int64 vs double core: bit-exact equality on randomized dyadic vectors
 *  - canonical vs browser contract structure: rounding placement invariants
 */
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../src/numeric/f13.cuh"
#include "../src/numeric/num_core.cuh"
#include "fixture_loader.h"
#include "oracle_bridge.h"
#include "test_main.h"

using namespace nrsm30;
using namespace nrfix;

namespace {

/* Decode a f16-stored E4 value exactly as the fixtures carry it. */
inline float fixtureOperand(uint16_t bits) { return f16ToF32(bits); }

/* Single-group raw sum through the double reference twin (no publication). */
float rawGroupRef(const float* a, const float* b, int count, float acc) {
  /* adaFp8Fdpa16Ref returns the RNE-published value; reconstruct the raw sum
   * by replicating its double accumulation without the final roundF16. */
  if (std::isinf(acc) || std::isnan(acc)) return acc;
  int maximumExponent = -21;
  if (acc != 0.0f) maximumExponent = f16Exponent(acc);
  for (int i = 0; i < count; ++i)
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int e = e4m3Exponent(a[i]) + e4m3Exponent(b[i]);
      if (e > maximumExponent) maximumExponent = e;
    }
  double fused = 0.0;
  if (acc != 0.0f) {
    int exponent = f16Exponent(acc);
    float significand = acc * std::ldexp(1.0f, -exponent);
    fused += std::trunc(significand * std::ldexp(1.0f, exponent - maximumExponent + 13)) * 0.0001220703125;
  }
  for (int i = 0; i < count; ++i) {
    if (a[i] != 0.0f && b[i] != 0.0f) {
      int ea = e4m3Exponent(a[i]), eb = e4m3Exponent(b[i]);
      float sa = a[i] * std::ldexp(1.0f, -ea), sb = b[i] * std::ldexp(1.0f, -eb);
      fused += std::trunc(sa * sb * std::ldexp(1.0f, ea + eb - maximumExponent + 13)) * 0.0001220703125;
    }
  }
  return (float)(fused * std::ldexp(1.0, maximumExponent));
}

/* Multi-group raw chain over fixture data (browser-v1), double oracle twin.
 * Chunk-aware like the implementation: the final 32-chunk may be one 16-group. */
float rawChainRef(const float* aRow, const std::vector<float>& w, uint32_t K,
                  uint32_t Nmatrix, uint32_t column, float seed, uint32_t partition) {
  float sums = seed;
  float partitionSums = 0.0f;
  std::vector<float> da(32), db(32);
  for (uint32_t kb = 0; kb < K; kb += 32) {
    uint32_t chunk = K - kb < 32u ? K - kb : 32u;
    for (uint32_t k = 0; k < chunk; ++k) {
      da[k] = aRow[kb + k];
      db[k] = w[(size_t)(kb + k) * Nmatrix + column];
    }
    sums = rawGroupRef(da.data(), db.data(), 16, sums);
    if (chunk > 16u) sums = rawGroupRef(da.data() + 16, db.data() + 16, chunk - 16u, sums);
    if (partition && (((kb + chunk) % partition) == 0 || kb + chunk >= K)) {
      partitionSums = kb < partition ? sums : partitionSums + sums;
      sums = 0.0f;
    }
  }
  return partition ? partitionSums : sums;
}

}  // namespace

namespace nrtest {

bool runF13(const std::string& fixtureDir) {
  Reporter reporter;
  reporter.suite = "f13.host";
  g_reporter = &reporter;

  /* 1: single-group fixture (raw FP32 group sum, no publication rounding). */
  {
    std::vector<F13GroupRecord> records = readF13Groups(fixtureDir + "/f13/f13-integer-groups.bin");
    NR_CHECK_MSG(records.size() == 4096, "f13-integer-groups must carry 4096 records");
    size_t rawFailures = 0, fixedVsDoubleFailures = 0, publishedFailures = 0;
    for (size_t r = 0; r < records.size(); ++r) {
      float a[16], b[16];
      for (int i = 0; i < 16; ++i) {
        a[i] = fixtureOperand(records[r].a[i]);
        b[i] = fixtureOperand(records[r].b[i]);
      }
      float rawFixed = f13GroupRaw(a, b, 16, records[r].incoming);
      float rawDouble = rawGroupRef(a, b, 16, records[r].incoming);
      if (f32Bits(rawFixed) != f32Bits(records[r].expected)) {
        if (++rawFailures <= 4) NR_CHECK_BITS(f32Bits(rawFixed), f32Bits(records[r].expected), "group raw sum vs fixture");
      }
      if (f32Bits(rawFixed) != f32Bits(rawDouble)) {
        if (++fixedVsDoubleFailures <= 4) NR_CHECK_BITS(f32Bits(rawFixed), f32Bits(rawDouble), "int64 core vs double core");
      }
      /* The canonical publication of the same group must round to half RNE. */
      float published = f13GroupCanonical(a, b, 16, records[r].incoming);
      if (!std::isinf(records[r].expected) && !std::isnan(records[r].expected) &&
          f32Bits(published) != f32Bits(roundF16(records[r].expected))) {
        if (++publishedFailures <= 4)
          NR_CHECK_BITS(f32Bits(published), f32Bits(roundF16(records[r].expected)), "canonical group publication");
      }
    }
    NR_CHECK_MSG(rawFailures == 0, "f13 groups: all 4096 raw sums must match the fixture");
    NR_CHECK_MSG(fixedVsDoubleFailures == 0,
                 "f13 groups: int64 core must be bit-identical to the double core");
    NR_CHECK_MSG(publishedFailures == 0, "f13 groups: canonical publication must be RNE half");
  }

  /* 2: multi-group GEMM fixtures with partitions and scaled seeds. Tests the
   * port's actual gemmFp8Element (code operands) AND the test-local double
   * chain against the fixture's expected values; the two must agree. */
  {
    const char* files[6] = {"f13-integer-gemm-00.bin", "f13-integer-gemm-01.bin",
                            "f13-integer-gemm-02.bin", "f13-integer-gemm-03.bin",
                            "f13-integer-gemm-04.bin", "f13-integer-gemm-05.bin"};
    for (const char* file : files) {
      F13GemmCase c = readF13Gemm(fixtureDir + "/f13/" + file);
      NR_CHECK_MSG(c.k % 16 == 0, "fixture K must be a multiple of 16");
      std::vector<float> a(c.a.size()), w(c.w.size());
      std::vector<uint8_t> aCodes(c.a.size()), wCodes(c.w.size());
      for (size_t i = 0; i < c.a.size(); ++i) {
        a[i] = fixtureOperand(c.a[i]);
        aCodes[i] = e4m3FromF16Bits(c.a[i]);
      }
      for (size_t i = 0; i < c.w.size(); ++i) {
        w[i] = fixtureOperand(c.w[i]);
        wCodes[i] = e4m3FromF16Bits(c.w[i]);
      }
      size_t failures = 0, rtzFailures = 0, e4Failures = 0, twinFailures = 0;
      size_t contractDiffs = 0;
      for (uint32_t row = 0; row < c.m; ++row) {
        for (uint32_t col = 0; col < c.n; ++col) {
          /* browser-v1 seed: FP32 residual * scale, un-rounded. */
          float seed = f16ToF32(c.residual[(size_t)row * c.n + col]) * f16ToF32(c.scale[col]);
          size_t index = (size_t)row * c.n + col;

          /* The port's implementation, from the same E4 codes. */
          float mine = gemmFp8Element<NR_SM30_CONTRACT_BROWSER_V1>(
              aCodes.data() + (size_t)row * c.k, wCodes.data(), c.k, c.n, col, seed,
              (int)c.partition);
          if (f32Bits(mine) != f32Bits(c.expected[index])) {
            if (++failures <= 4) NR_CHECK_BITS(f32Bits(mine), f32Bits(c.expected[index]), std::string(file) + " implementation vs expected");
          }
          if (halfRtzBits(mine) != c.rawRtz[index]) {
            if (++rtzFailures <= 4) NR_CHECK_BITS(halfRtzBits(mine), c.rawRtz[index], std::string(file) + " RTZ half");
          }
          uint8_t e4 = e4m3CodeNearestBrowser(mine);
          if (e4 != c.e4[index]) {
            if (++e4Failures <= 4) NR_CHECK_BITS(e4, c.e4[index], std::string(file) + " direct E4");
          }

          /* The test-local double twin must agree with the implementation. */
          float twin = rawChainRef(a.data() + (size_t)row * c.k, w, c.k, c.n, col, seed, c.partition);
          if (f32Bits(twin) != f32Bits(c.expected[index])) {
            if (++twinFailures <= 4) NR_CHECK_BITS(f32Bits(twin), f32Bits(c.expected[index]), std::string(file) + " double twin vs expected");
          }

          /* Canonical semantics round between groups: on multi-group chains
           * the two contracts must produce witnesses that differ somewhere. */
          float canonical = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(
              aCodes.data() + (size_t)row * c.k, wCodes.data(), c.k, c.n, col, seed,
              (int)c.partition);
          if (canonical != mine) ++contractDiffs;
        }
      }
      NR_CHECK_MSG(failures == 0, std::string(file) + ": raw FP32 chain must match expected");
      NR_CHECK_MSG(rtzFailures == 0, std::string(file) + ": RTZ half publication must match");
      NR_CHECK_MSG(e4Failures == 0, std::string(file) + ": direct E4 publication must match");
      NR_CHECK_MSG(twinFailures == 0, std::string(file) + ": double twin must match expected");
      if (c.k > 16)
        NR_CHECK_MSG(contractDiffs > 0,
                     std::string(file) + ": canonical and browser contracts must be distinguishable");
    }
  }

  /* 3: int64 core vs the vendored upstream adaFp8Fdpa16 (double, published)
   * on randomized vectors spanning the E4M3 domain. */
  {
    Xorshift rng{0x5eed1234u};
    size_t failures = 0;
    for (int trial = 0; trial < 4096; ++trial) {
      float a[16], b[16];
      for (int i = 0; i < 16; ++i) {
        a[i] = e4m3ToF32((uint8_t)rng.next());
        b[i] = e4m3ToF32((uint8_t)rng.next());
      }
      float acc = (trial % 4 == 0) ? 0.0f : roundF16(f32FromBits(rng.next() >> 9));
      float mine = f13GroupCanonical(a, b, 16, acc);
      float oracle = oracleAdaFp8Fdpa16(a, b, 16, acc);
      if (f32Bits(mine) != f32Bits(oracle)) {
        if (++failures <= 4) NR_CHECK_BITS(f32Bits(mine), f32Bits(oracle), "canonical group vs upstream oracle");
      }
    }
    NR_CHECK_MSG(failures == 0,
                 "f13 canonical groups must be bit-identical to upstream adaFp8Fdpa16");
  }

  /* 4: F24 f16 chain vs the vendored oracle. */
  {
    Xorshift rng{0x0ddba11u};
    size_t failures = 0;
    for (int trial = 0; trial < 2048; ++trial) {
      float a[8], b[8];
      for (int i = 0; i < 8; ++i) {
        a[i] = f16ToF32((uint16_t)rng.next());
        b[i] = f16ToF32((uint16_t)rng.next());
      }
      float acc = (trial % 3 == 0) ? 0.0f : f16ToF32((uint16_t)rng.next());
      float mine = adaF16Fdpa8(a, b, 8, acc);
      float oracle = oracleAdaF16Fdpa8(a, b, 8, acc);
      if (f32Bits(mine) != f32Bits(oracle)) {
        if (++failures <= 4) NR_CHECK_BITS(f32Bits(mine), f32Bits(oracle), "F24 chain vs upstream oracle");
      }
    }
    NR_CHECK_MSG(failures == 0, "adaF16Fdpa8 must be bit-identical to the upstream oracle");
  }

  g_reporter = nullptr;
  return reporter.finish();
}

}  // namespace nrtest
