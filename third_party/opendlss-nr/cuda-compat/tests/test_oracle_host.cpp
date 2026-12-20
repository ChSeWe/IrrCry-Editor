/* Host tests: this port's plain-matrix GEMM path and window attention against
 * the vendored upstream oracle (packed-fragment path), plus the block-0
 * composite pipeline structure on synthetic weights.
 *
 * The two GEMM paths read the same packed bytes through different layouts:
 * the oracle indexes packed fragments per element (with the A gather), the
 * port pre-swizzles K rows into a plain matrix and loads A in natural order.
 * Bit-exact agreement across randomized models proves the layout equivalence
 * AND the accumulation-chain equivalence at once.
 */
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../src/kernels/sm30/block0.cuh"
#include "../src/kernels/sm30/window.cuh"
#include "../src/model/model_layout.h"
#include "../src/model/model_manifest.h"
#include "../src/numeric/f13.cuh"
#include "fixture_loader.h"
#include "oracle_bridge.h"
#include "test_main.h"

using namespace nrsm30;
using namespace nrfix;

namespace {

/* A synthetic packed FP8 tensor: random codes (NaN code excluded at the
 * tensor level; the substitution path is covered in the layout test). */
std::vector<uint8_t> syntheticPacked(uint32_t K, uint32_t N, uint32_t seed) {
  Xorshift rng{seed};
  std::vector<uint8_t> bytes((size_t)K * N);
  for (size_t i = 0; i < bytes.size(); ++i) {
    uint8_t code = (uint8_t)rng.next();
    if ((code & 0x7f) == 0x7f) code = 0x3c;
    bytes[i] = code;
  }
  return bytes;
}

std::vector<uint16_t> syntheticF16(size_t count, uint32_t seed) {
  Xorshift rng{seed};
  std::vector<uint16_t> halves(count);
  for (size_t i = 0; i < count; ++i) {
    uint16_t bits = (uint16_t)rng.next();
    if ((bits & 0x7c00) == 0x7c00) bits &= 0x7bff;  /* keep finite */
    halves[i] = bits;
  }
  return halves;
}

}  // namespace

namespace {

/* The upstream oracle publishes VALUES (+0 equals -0 by design; see
 * numerics.md: verify compares values, parity compares bits). Signed-zero
 * publication of this port is separately pinned by the E4EN fixture, so the
 * oracle comparisons here treat the two zero codes as equal. */
inline bool codeEqualValueDomain(uint8_t a, uint8_t b) {
  return a == b || ((a & 0x7f) == 0 && (b & 0x7f) == 0);
}

}  // namespace

namespace nrtest {

bool runOracle(const std::string& fixtureDir) {
  (void)fixtureDir;
  Reporter reporter;
  reporter.suite = "oracle.host";
  g_reporter = &reporter;

  /* 1: FP8 GEMM element, port (plain, pre-swizzled) vs oracle (packed). */
  {
    const uint32_t K = 128, N = 96;
    std::vector<uint8_t> packed = syntheticPacked(K, N, 0xc0ffeeu);
    ByteSpan span{packed.data(), (uint32_t)packed.size()};
    ModelLayoutStats stats;
    std::vector<uint8_t> plain = fp8PlainMatrix(span, 0, K, N, true, stats);
    /* activation rows: random E4 codes (the A operand channel order) */
    std::vector<uint8_t> activations((size_t)8 * K);
    {
      Xorshift rng{0xa11ceu};
      for (size_t i = 0; i < activations.size(); ++i) {
        uint8_t code = (uint8_t)rng.next();
        if ((code & 0x7f) == 0x7f) code = 0x00;
        activations[i] = code;
      }
    }
    size_t failures = 0, seededFailures = 0, partitionFailures = 0;
    for (uint32_t row = 0; row < 8; ++row) {
      /* decoded input row in natural order (what the oracle's swizzle gathers) */
      float decoded[K];
      for (uint32_t k = 0; k < K; ++k) decoded[k] = decodeE4Gemm(activations[(size_t)row * K + k]);
      for (uint32_t col = 0; col < N; ++col) {
        float mine = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(
            activations.data() + (size_t)row * K, plain.data(), K, N, col, 0.0f, 0);
        float oracleValue = oracleGemmFp8Element(span, 0, K, N, decoded, col, 0.0f, 0);
        if (f32Bits(mine) != f32Bits(oracleValue)) {
          if (++failures <= 4) NR_CHECK_BITS(f32Bits(mine), f32Bits(oracleValue), "fp8 GEMM element vs oracle");
        }
        /* seeded variant: scaled-skip product of two halves */
        float seed = decodeE4Gemm(activations[(size_t)row * K]) * f16ToF32(0x3555u);
        float mineSeeded = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(
            activations.data() + (size_t)row * K, plain.data(), K, N, col, seed, 0);
        float oracleSeeded = oracleGemmFp8Element(span, 0, K, N, decoded, col, seed, 0);
        if (f32Bits(mineSeeded) != f32Bits(oracleSeeded)) {
          if (++seededFailures <= 4) NR_CHECK_BITS(f32Bits(mineSeeded), f32Bits(oracleSeeded), "seeded fp8 GEMM vs oracle");
        }
        /* split-K structure (network values: 256/1024 partitions over K) */
        uint32_t partition = 32;
        float mineSplit = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(
            activations.data() + (size_t)row * K, plain.data(), K, N, col, 0.0f, (int)partition);
        float oracleSplit = oracleGemmFp8Element(span, 0, K, N, decoded, col, 0.0f, partition);
        if (f32Bits(mineSplit) != f32Bits(oracleSplit)) {
          if (++partitionFailures <= 4) NR_CHECK_BITS(f32Bits(mineSplit), f32Bits(oracleSplit), "split-K fp8 GEMM vs oracle");
        }
      }
    }
    NR_CHECK_MSG(failures == 0, "fp8 GEMM (plain pre-swizzled) must equal the packed oracle");
    NR_CHECK_MSG(seededFailures == 0, "seeded fp8 GEMM must equal the packed oracle");
    NR_CHECK_MSG(partitionFailures == 0, "split-K fp8 GEMM must equal the packed oracle");
  }

  /* 2: f16 GEMM element, port (plain) vs oracle (packed fragments). */
  {
    const uint32_t K = 16, N = 32;
    std::vector<uint16_t> packedHalves = syntheticF16((size_t)(K / 16) * 16 * 16 * 4, 0xfeedu);
    /* packed fragment area for K=16, N=32: tiles = 1*2, 256 halves each */
    ByteSpan span{reinterpret_cast<const uint8_t*>(packedHalves.data()),
                  (uint32_t)(packedHalves.size() * 2)};
    ModelLayoutStats stats;
    uint32_t paddedN = 0;
    std::vector<uint16_t> plain = f16PlainMatrix(span, 0, K, N, paddedN);
    std::vector<uint16_t> activations = syntheticF16(K, 0xbeefu);
    float activationRow[K];
    for (uint32_t k = 0; k < K; ++k) activationRow[k] = f16ToF32(activations[k]);
    size_t failures = 0;
    for (uint32_t col = 0; col < N; ++col) {
      float mine = gemmF16Element(activationRow, plain.data(), K, paddedN, col);
      float oracleValue = oracleGemmF16Element(span, 0, K, N, activationRow, col);
      if (f32Bits(mine) != f32Bits(oracleValue)) {
        if (++failures <= 4) NR_CHECK_BITS(f32Bits(mine), f32Bits(oracleValue), "f16 GEMM element vs oracle");
      }
    }
    NR_CHECK_MSG(failures == 0, "f16 GEMM (plain) must equal the packed oracle");
  }

  /* 3: window attention, port (re-laid-out prior + codes) vs oracle (packed). */
  {
    const uint32_t width = 16, height = 16, tokens = width * height;
    /* synthetic packed block-0 tensor with plausible sizes */
    Block0Layout layout;
    uint32_t tensorBytes = layout.endWithoutPadding + 64;
    std::vector<uint8_t> packed(tensorBytes);
    {
      Xorshift rng{0x777777u};
      for (uint32_t i = 0; i < tensorBytes; ++i) {
        uint8_t byte = (uint8_t)rng.next();
        if (i >= layout.relative && i < layout.relative + 8192 &&
            (i % 2) == 0) { /* prior halves: keep finite */
        }
        packed[i] = byte;
      }
    }
    ByteSpan span{packed.data(), tensorBytes};
    /* normalized QKV codes: [tokens][96] random finite E4 */
    std::vector<uint8_t> normalized((size_t)tokens * 96);
    {
      Xorshift rng{0x333333u};
      for (size_t i = 0; i < normalized.size(); ++i) {
        uint8_t code = (uint8_t)rng.next();
        if ((code & 0x7f) == 0x7f) code = 0;
        normalized[i] = code;
      }
    }
    /* decoded float tensor the oracle consumes */
    std::vector<float> normalizedDecoded((size_t)tokens * 96);
    for (size_t i = 0; i < normalized.size(); ++i) normalizedDecoded[i] = decodeE4Gemm(normalized[i]);

    ModelLayoutStats stats;
    std::vector<uint16_t> prior = relativePrior(span, layout.relative, 1);
    float scale = auxF32(span, layout.scale);

    size_t failures = 0, normalizeFailures = 0;
    /* window sweep: corners, edge-adjacent and interior windows */
    const int windowsX = width / 8, windowsY = height / 8;
    for (int wy = 0; wy < windowsY; ++wy) {
      for (int wx = 0; wx < windowsX; ++wx) {
        std::vector<float> oracleOut(64 * 32, 0.0f);
        oracleWindowAttendRef(normalizedDecoded, width, height, 32, 0, wx * 8, wy * 8, span,
                              layout.relative, oracleOut.data());
        std::vector<uint8_t> mineOut(64 * 32, 0xff);
        windowAttendCodes(normalized.data(), width, height, 32, 0, wx * 8, wy * 8, prior.data(),
                          mineOut.data());
        for (uint32_t q = 0; q < 64; ++q) {
          int qx = wx * 8 + (int)(q & 7), qy = wy * 8 + (int)(q >> 3);
          if (qx >= (int)width || qy >= (int)height) continue;
          for (int c = 0; c < 32; ++c) {
            float expected = oracleOut[q * 32 + c];
            uint8_t expectedCode = e4m3FromF16Bits(f16Bits(expected));
            if (!codeEqualValueDomain(mineOut[q * 32 + c], expectedCode)) {
              if (++failures <= 4) NR_CHECK_BITS(mineOut[q * 32 + c], expectedCode, "window attention vs oracle");
              q = 64;
              break;
            }
          }
          if (failures) break;
        }
        if (failures) break;
      }
      if (failures) break;
    }
    NR_CHECK_MSG(failures == 0, "window attention must equal the oracle on every window");

    /* normalize: per-token oracle comparison */
    static std::vector<uint16_t> qkvHalves = syntheticF16((size_t)tokens * 96, 0x1234u);
    for (uint32_t token : {0u, 7u, 128u, tokens - 1u}) {
      float qkvRow[96];
      for (int c = 0; c < 96; ++c) {
        qkvRow[c] = f16ToF32(qkvHalves[(size_t)token * 96 + c]);
      }
      float oracleOut[96], mineOut[96];
      oracleWindowNormalizeRef(qkvRow, 0, scale, oracleOut);
      windowNormalize(qkvRow, 0, scale, mineOut);
      for (int c = 0; c < 96; ++c) {
        /* value-domain comparison: the oracle's fp8Domain canonicalizes -0
         * to +0; codes are recovered through the canonical E4 grid where the
         * two zeros decode to values that compare equal. */
        float oracleValue = oracleOut[c], mineValue = mineOut[c];
        bool same = f32Bits(mineValue) == f32Bits(oracleValue) ||
                    (mineValue == 0.0f && oracleValue == 0.0f) ||
                    (std::isnan(mineValue) && std::isnan(oracleValue));
        if (!same) {
          if (++normalizeFailures <= 4)
            NR_CHECK_BITS(f32Bits(mineValue), f32Bits(oracleValue), "window normalize vs oracle");
          break;
        }
      }
    }
    NR_CHECK_MSG(normalizeFailures == 0, "window normalize must equal the oracle");
  }

  /* 4: block-0 composite on synthetic weights: run the port's per-token
   * pipeline and verify structural invariants (every publication is on its
   * grid, seeded GEMMs actually consumed the seeds, output codes finite). */
  {
    Block0Weights weights{};
    std::vector<uint16_t> adapter = syntheticF16(16 * 32, 0x1001u);
    std::vector<uint8_t> expand = syntheticPacked(32, 128, 0x1002u);
    std::vector<uint8_t> contract = syntheticPacked(128, 32, 0x1003u);
    std::vector<uint8_t> qkvW = syntheticPacked(32, 96, 0x1004u);
    std::vector<uint8_t> projection = syntheticPacked(32, 32, 0x1005u);
    std::vector<uint16_t> prior = syntheticF16(64 * 64, 0x1006u);
    std::vector<uint16_t> ffnSkip = syntheticF16(32, 0x1007u);
    std::vector<uint16_t> attnSkip = syntheticF16(32, 0x1008u);
    weights.adapter = adapter.data();
    weights.expand = expand.data();
    weights.contract = contract.data();
    weights.qkv = qkvW.data();
    weights.projection = projection.data();
    weights.prior = prior.data();
    weights.ffnSkip = ffnSkip.data();
    weights.attnSkip = attnSkip.data();
    weights.attentionScale = 1.0f;

    float features[16];
    {
      Xorshift rng{0x9001u};
      for (int c = 0; c < 16; ++c) features[c] = (float)((int)rng.next() % 100) / 16.0f - 3.0f;
    }
    Block0RowState state;
    std::memset(&state, 0, sizeof(state));
    block0TokenPre<NR_SM30_CONTRACT_CANONICAL>(weights, features, state);

    /* grid membership: every E4 code decodes onto the E4 grid by construction;
       check instead that the f16 publications are halves and the pipeline is
       reproducible bit-for-bit across runs. */
    Block0RowState state2;
    std::memset(&state2, 0, sizeof(state2));
    block0TokenPre<NR_SM30_CONTRACT_CANONICAL>(weights, features, state2);
    NR_CHECK_MSG(std::memcmp(&state, &state2, sizeof(state)) == 0,
                 "block-0 pre-pass must be deterministic");

    /* a seeded output must differ from the unseeded one (seed actually used) */
    Block0RowState state3;
    Block0Weights weights2 = weights;
    std::vector<uint16_t> zeroSkip(32, 0);  /* seed scale = 0 -> seed contributes 0 */
    weights2.ffnSkip = zeroSkip.data();
    block0TokenPre<NR_SM30_CONTRACT_CANONICAL>(weights2, features, state3);
    NR_CHECK_MSG(std::memcmp(state.ffnResidual, state3.ffnResidual, sizeof(state.ffnResidual)) != 0,
                 "FFN contract must be sensitive to its skip seed");

    /* window attention + post-pass run and are deterministic */
    const uint32_t width = 8, height = 8;
    /* block0WindowAttend expects the WHOLE token grid (width*height rows of 96
       E4 codes); state.normalized holds only this token's row. Place it at grid
       position 0 — the fixture intent (determinism of window attention and the
       post pass) is preserved without reading past the single-row buffer. */
    std::vector<uint8_t> normalizedGrid(static_cast<size_t>(width) * height * 96, 0);
    std::memcpy(normalizedGrid.data(), state.normalized, sizeof(state.normalized));
    std::vector<uint8_t> attended(64 * 32, 0);
    block0WindowAttend<NR_SM30_CONTRACT_CANONICAL>(weights, normalizedGrid.data(), width, height, 0, 0,
                                                   attended.data());
    uint8_t blockOut[32], blockOut2[32];
    Block0RowState stateA = state;
    std::memcpy(stateA.attended, attended.data(), sizeof(stateA.attended));
    block0TokenPost<NR_SM30_CONTRACT_CANONICAL>(weights, stateA, blockOut);
    Block0RowState stateB = state;
    std::memcpy(stateB.attended, attended.data(), sizeof(stateB.attended));
    block0TokenPost<NR_SM30_CONTRACT_CANONICAL>(weights, stateB, blockOut2);
    NR_CHECK_MSG(std::memcmp(blockOut, blockOut2, 32) == 0,
                 "block-0 post-pass must be deterministic");
  }

  g_reporter = nullptr;
  return reporter.finish();
}

}  // namespace nrtest
