/* Host tests: scalar numerics against the checked-in oracles.
 *  - E4EN: e4m3FromF16Bits over ALL 65536 half bit patterns
 *  - E4DE: e4m3ToF32 bit patterns over all 256 codes
 *  - SILU: mpCubicSilu over all finite halves (upstream fixture)
 *  - EXPW: expWeight over all finite halves (upstream fixture)
 *  - F16B: f16Bits RNE over 32768 xorshift f32 bit patterns
 *  - browser-silu-observed: SiLU f16 + E4 vs observed Chrome/Vulkan behavior
 */
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../src/numeric/num_core.cuh"
#include "fixture_loader.h"
#include "oracle_bridge.h"
#include "test_main.h"

using namespace nrsm30;
using namespace nrfix;

namespace {

bool finiteHalf(uint32_t bits) { return (bits & 0x7c00u) != 0x7c00u; }

}  // namespace

namespace nrtest {

bool runNumerics(const std::string& fixtureDir) {
  Reporter reporter;
  reporter.suite = "numerics.host";
  g_reporter = &reporter;

  NumericsFixture fix = readNumerics(fixtureDir + "/numerics.bin");
  const auto& e4en = fix.sections.at("E4EN");
  const auto& e4de = fix.sections.at("E4DE");
  const auto& silu = fix.sections.at("SILU");
  const auto& expw = fix.sections.at("EXPW");
  const auto& f16b = fix.sections.at("F16B");

  size_t siluFailures = 0, expwFailures = 0, e4enFailures = 0, f16bFailures = 0;

  for (uint32_t bits = 0; bits < 65536; ++bits) {
    uint8_t encoded = e4m3FromF16Bits((uint16_t)bits);
    if (encoded != e4en[bits]) {
      if (++e4enFailures <= 4) NR_CHECK_BITS(encoded, e4en[bits], "E4EN mismatch at half pattern");
    }
    /* Round-trip identity through f32: exact for finite halves and the two
     * infinities; NaN payloads re-canonicalize to the quiet NaN, which the
     * upstream fixture also treats as NaN-equivalent. */
    uint16_t back = f16Bits(f16ToF32((uint16_t)bits));
    if ((bits & 0x7c00u) == 0x7c00u && (bits & 0x03ffu)) {
      NR_CHECK_MSG((back & 0x7c00u) == 0x7c00u && (back & 0x03ffu),
                   "NaN round-trip must stay a NaN pattern");
    } else {
      NR_CHECK_BITS(back, bits, "f16 round-trip");
    }
    if (finiteHalf(bits)) {
      uint16_t siluResult = f16Bits(mpCubicSilu(f16ToF32((uint16_t)bits)));
      if (siluResult != read16(silu.data() + bits * 2)) {
        if (++siluFailures <= 4) NR_CHECK_BITS(siluResult, read16(silu.data() + bits * 2), "SILU mismatch");
      }
      uint16_t expwResult = f16Bits(expWeight(f16ToF32((uint16_t)bits)));
      if (expwResult != read16(expw.data() + bits * 2)) {
        if (++expwFailures <= 4) NR_CHECK_BITS(expwResult, read16(expw.data() + bits * 2), "EXPW mismatch");
      }
    }
    if (bits < 256) {
      /* The E4DE section records the substituted decode: the two NaN codes
       * publish as signed zeros (sign survives), all other codes decode
       * exactly. This is the load-time rule the GEMM consumes. */
      float decoded = e4m3ToF32Published((uint8_t)bits);
      NR_CHECK_BITS(f32Bits(decoded), read32(e4de.data() + bits * 4), "E4DE mismatch");
      /* the encode of a decoded code reproduces the code (NaN -> 0 by design) */
      uint16_t decodedAsHalf = f16Bits(decoded);
      uint8_t reencoded = ((bits & 0x7f) == 0x7f) ? 0 : e4m3FromF16Bits(decodedAsHalf);
      uint8_t expectedCode = ((bits & 0x7f) == 0x7f) ? 0 : (uint8_t)bits;
      NR_CHECK_BITS(reencoded, expectedCode, "E4 encode(decode(code))");
    }
  }
  NR_CHECK_MSG(e4enFailures == 0, "E4EN: all 65536 half patterns must encode identically");
  NR_CHECK_MSG(siluFailures == 0, "SILU: all finite halves must match the upstream fixture");
  NR_CHECK_MSG(expwFailures == 0, "EXPW: all finite halves must match the upstream fixture");

  /* F16B: 32768 xorshift-generated f32 patterns, expected RNE half. */
  Xorshift rng{0x9e3779b9u};
  for (size_t i = 0; i < 32768; ++i) {
    uint32_t bits = rng.next();
    float value = f32FromBits(bits);
    uint16_t expected = read16(f16b.data() + i * 2);
    uint16_t actual = f16Bits(value);
    if (actual != expected) {
      if (++f16bFailures <= 4) NR_CHECK_BITS(actual, expected, "F16B mismatch");
    }
  }
  NR_CHECK_MSG(f16bFailures == 0, "F16B: 32768 f32->f16 RNE cases must match");

  /* The upstream oracle's fp8Domain must agree with the two-step publication
   * for every half value (the only kind the pipeline publishes). This ties
   * the vendored oracle to this port's numeric core on the E4 grid. */
  {
    /* The browser table pins the browser-compat-v1 SiLU: FP32 fused inner and
     * polynomial steps, final FP32 multiply, saturating RTZ half, direct E4.
     * (The canonical RNE chain was already checked against SILU above.) */
    const std::vector<BrowserSiluRow> browser = readBrowserSilu(fixtureDir + "/browser-silu-observed.bin");
    size_t siluObservedFailures = 0, e4ObservedFailures = 0;
    for (uint32_t bits = 0; bits < 65536; ++bits) {
      if (!finiteHalf(bits)) continue;
      float input = f16ToF32((uint16_t)bits);
      float raw = mpCubicSiluBrowserRaw(input);
      uint16_t activated = halfRtzBits(raw);
      if (activated != browser[bits].silu) {
        if (++siluObservedFailures <= 4)
          NR_CHECK_BITS(activated, browser[bits].silu, "browser SiLU mismatch");
      }
      uint8_t packed = e4m3CodeSiluBrowser(raw);
      if (packed != browser[bits].e4) {
        if (++e4ObservedFailures <= 4)
          NR_CHECK_BITS(packed, browser[bits].e4, "browser SiLU E4 mismatch");
      }
    }
    NR_CHECK_MSG(siluObservedFailures == 0,
                 "SiLU must reproduce the observed browser table (all finite halves)");
    NR_CHECK_MSG(e4ObservedFailures == 0,
                 "E4 publication must reproduce the observed browser packing");
  }

  /* The vendored upstream fp8Domain equals this port's fp8Domain for all
   * half-valued inputs. */
  for (uint32_t bits = 0; bits < 65536; ++bits) {
    float value = f16ToF32((uint16_t)bits);
    if (!finiteHalf(bits)) continue;
    /* Value-domain comparison: ref's fp8Domain canonicalizes -0 to +0 (its
     * callers compare values, not bits), while this port's fp8Domain preserves
     * the sign of zero per the E4EN table. NaN equals NaN. */
    float mine = nrsm30::fp8Domain(value);
    float oracle = nrtest::oracleFp8Domain(value);
    bool same = f32Bits(mine) == f32Bits(oracle) ||
                (mine == 0.0f && oracle == 0.0f) ||
                (std::isnan(mine) && std::isnan(oracle));
    ++g_reporter->checks;
    if (!same) g_reporter->fail(__FILE__, __LINE__, "fp8Domain (port) vs upstream oracle");
  }

  g_reporter = nullptr;
  return reporter.finish();
}

}  // namespace nrtest
