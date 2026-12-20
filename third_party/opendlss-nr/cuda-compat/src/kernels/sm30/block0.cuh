/* Composite block-0 pipeline, the SM30 port's gate-C4 integration proof.
 * Mirrors upstream src/verify.cpp's kernel-by-kernel list with the canonical
 * publications:
 *
 *   1. 16->32 f16 input adapter GEMM (F24 chain)            -> projectedFp16
 *   2. E4M3 publication of the adapter output               -> projected
 *   3. FFN expand GEMM (F13) + cubic SiLU + E4 publication  -> ffn
 *   4. FFN contract GEMM (F13) seeded with the scaled skip  -> ffnResidual
 *      and its E4 publication                               -> ffnQuantized
 *   5. fused Q|K|V GEMM (F13), f16 output                   -> qkv
 *   6. window cosine normalization                          -> normalized
 *   7. window attention (softmax tree, F13 value chain)     -> attended
 *   8. projection GEMM (F13) seeded with the attention skip -> adapterRaw
 *   9. E4 publication                                       -> block output
 *
 * Contract notes:
 *  - Canonical mode (default) publishes E4 through the half grid (RNE) and
 *    rounds every f16 publication with RNE, exactly like upstream.
 *  - Browser-v1 mode reproduces the observed browser publications at the
 *    GEMM boundaries (RTZ half, direct f32->E4, FP32 between F13 groups) but
 *    keeps the canonical window-attention arithmetic: no checked-in fixture
 *    pins the browser's window RTZ nuances, so this port makes no
 *    browser-window claim (docs/arithmetic.md carries the exact statement).
 *
 * Weights arrive as plain pre-swizzled matrices (model_layout.h); scales and
 * prior as their re-laid-out vectors. Everything here is portable single-token
 * or single-window code; the device runtime maps the same bodies onto SM30
 * kernels.
 */
#ifndef NR_SM30_BLOCK0_CUH
#define NR_SM30_BLOCK0_CUH

#include "../../numeric/f13.cuh"
#include "../../numeric/num_core.cuh"
#include "window.cuh"

#include <cmath>

namespace nrsm30 {

struct Block0Weights {
  const uint16_t* adapter;    /* plain [16][32] f16 codes (paddedN = 32) */
  const uint8_t* expand;      /* plain swizzled [32][128] E4 codes */
  const uint8_t* contract;    /* plain swizzled [128][32] E4 codes */
  const uint8_t* qkv;         /* plain swizzled [32][96] E4 codes */
  const uint8_t* projection;  /* plain swizzled [32][32] E4 codes */
  const uint16_t* prior;      /* [64][64] f16 codes, natural query, physical key */
  const uint16_t* ffnSkip;    /* [32] f16 codes */
  const uint16_t* attnSkip;   /* [32] f16 codes */
  float attentionScale;       /* learned f32 scale, head 0 */
};

/* Publication selectors shared by every stage. */
template <int Contract>
NR_SM30_FN uint16_t publishF16(float raw) {
  return Contract == NR_SM30_CONTRACT_CANONICAL ? f16Bits(raw) : halfRtzBits(raw);
}
template <int Contract>
NR_SM30_FN uint8_t publishE4(float raw) {
  return Contract == NR_SM30_CONTRACT_CANONICAL ? e4m3FromF16Bits(f16Bits(raw))
                                                : e4m3CodeNearestBrowser(raw);
}

/* Per-token state carried between the three passes. */
struct Block0RowState {
  uint16_t projectedFp16[32];
  uint8_t projected[32];
  uint8_t ffn[128];
  uint16_t ffnResidual[32];
  uint8_t ffnQuantized[32];
  uint16_t qkv[96];
  uint8_t normalized[96];
  uint8_t attended[32];
};

/* Stages 1-6 for one token. `state` receives every intermediate; the caller
 * decides which captures to copy out. */
template <int Contract>
NR_SM30_FN void block0TokenPre(const Block0Weights& w, const float* features /*16*/,
                               Block0RowState& state) {
  /* 1+2: input adapter (F24 f16 GEMM), dual publication. The FFN consumes the
   * E4-published adapter row, exactly like the graph. */
  float adapterRaw[32];
  for (uint32_t n = 0; n < 32; ++n) {
    adapterRaw[n] = gemmF16Element(features, w.adapter, 16, 32, n);
    state.projectedFp16[n] = publishF16<Contract>(adapterRaw[n]);
  }
  for (uint32_t n = 0; n < 32; ++n) state.projected[n] = publishE4<Contract>(adapterRaw[n]);

  /* 3: FFN expand + SiLU, input = decoded E4 adapter row. */
  for (uint32_t n = 0; n < 128; ++n) {
    float pre = gemmFp8Element<Contract>(state.projected, w.expand, 32, 128, n, 0.0f, 0);
    state.ffn[n] = Contract == NR_SM30_CONTRACT_CANONICAL
                       ? publishE4<Contract>(mpCubicSilu(pre))
                       : e4m3CodeSiluBrowser(pre);
  }

  /* 4: FFN contract, seeded with the scaled raw-adapter skip; dual
   * publication (raw f16 + E4). The seed product of two halves is exact in
   * f32; canonical mode rounds it once inside the GEMM element. */
  float residualRaw[32];
  for (uint32_t n = 0; n < 32; ++n) {
    float skipScale = f16ToF32(w.ffnSkip[n]);
    float initial = adapterRaw[n] * skipScale;
    residualRaw[n] = gemmFp8Element<Contract>(state.ffn, w.contract, 128, 32, n, initial, 0);
    state.ffnResidual[n] = publishF16<Contract>(residualRaw[n]);
    state.ffnQuantized[n] = publishE4<Contract>(residualRaw[n]);
  }

  /* 5: fused Q|K|V, input = decoded E4 FFN residual, f16 output. */
  for (uint32_t n = 0; n < 96; ++n) {
    float raw = gemmFp8Element<Contract>(state.ffnQuantized, w.qkv, 32, 96, n, 0.0f, 0);
    state.qkv[n] = publishF16<Contract>(raw);
  }

  /* 6: window cosine normalization (head 0; block 0 has one head). */
  float qkvRow[96];
  for (int c = 0; c < 96; ++c) qkvRow[c] = f16ToF32(state.qkv[c]);
  float normalizedValues[96];
  windowNormalize(qkvRow, 0, w.attentionScale, normalizedValues);
  for (int c = 0; c < 96; ++c) {
    /* The oracle publishes the normalize outputs through fp8Domain; canonical
     * mode's inputs are half values, so the two spellings agree. */
    state.normalized[c] = publishE4<NR_SM30_CONTRACT_CANONICAL>(normalizedValues[c]);
  }
}

/* Stage 7 for one window (origin windowX/windowY, head 0). Reads the
 * normalized codes of the whole full field (row-major [tokens][96]), writes
 * the attended codes of the valid tokens; out-of-field queries publish +0
 * (they never participate in the block output). */
template <int Contract>
NR_SM30_FN void block0WindowAttend(const Block0Weights& w, const uint8_t* normalizedAll,
                                   uint32_t width, uint32_t height, int windowX, int windowY,
                                   uint8_t* attendedAll /*[tokens][32]*/) {
  (void)Contract;  /* attention arithmetic is canonical in this port (see header) */
  windowAttendCodes(normalizedAll, width, height, 32, 0, windowX, windowY, w.prior, attendedAll);
}

/* Stages 8+9 for one token, after its window's attention pass. */
template <int Contract>
NR_SM30_FN void block0TokenPost(const Block0Weights& w, Block0RowState& state,
                                uint8_t* blockOut /*32*/) {
  float residualValues[32];
  for (int c = 0; c < 32; ++c) residualValues[c] = f16ToF32(state.ffnResidual[c]);
  for (uint32_t n = 0; n < 32; ++n) {
    float skipScale = f16ToF32(w.attnSkip[n]);
    float initial = residualValues[n] * skipScale;
    float raw = gemmFp8Element<Contract>(state.attended, w.projection, 32, 32, n, initial, 0);
    blockOut[n] = publishE4<Contract>(raw);
  }
}

}  // namespace nrsm30

#endif /* NR_SM30_BLOCK0_CUH */
