/* SM30 device kernels. Every kernel body delegates the arithmetic to the
 * portable cores (num_core.cuh / f13.cuh / window.cuh / block0.cuh), compiled
 * by nvcc for compute_30/sm_30; the kernels only implement indexing, staging
 * and launch geometry. No tensor cores, no WMMA, no cooperative groups, no
 * half2 arithmetic, no fast-math intrinsics: SM30 + the exactness contract
 * forbid all of them (scripts/audit_sm30.py enforces this statically).
 *
 * Conventions:
 *  - one thread per output element for elementwise and GEMM kernels;
 *  - GEMM kernels map COLUMNS to threadIdx.x (the retuned geometry): warp
 *    lanes cover consecutive output columns, so the dominant [K][N] weight
 *    reads and [M][N] output writes coalesce, while the activation byte per
 *    k-step is a same-address broadcast. The runtime's launch2D and the
 *    device tests' grids swap their grid dimensions to match;
 *  - kernel pointer parameters are __restrict__ (the runtime allocates
 *    distinct buffers) and __launch_bounds__ is pinned to the launched block
 *    size so nvcc can budget registers for the Kepler occupancy target;
 *  - window attention uses one 64-thread block per (window, head) with the
 *    keys/values staged in shared memory;
 *  - contract selection is a uniform runtime branch, not a per-thread one.
 */
#include <cuda_runtime.h>

// Keep the kernel definitions checked against the declarations consumed by
// runtime.cu. These declarations are also the cross-TU interface for RDC.
#include "kernels_sm30.cuh"
#include "../../numeric/f13.cuh"
#include "../../numeric/num_core.cuh"
#include "../sm30/block0.cuh"
#include "../sm30/window.cuh"

namespace nrsm30 {

/* ---------------- bulk conversions ---------------- */

__global__ __launch_bounds__(256) void kF32ToF16(uint16_t* __restrict__ out,
                                                 const float* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = f16Bits(in[i]);
}

__global__ __launch_bounds__(256) void kF16ToF32(float* __restrict__ out,
                                                 const uint16_t* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = f16ToF32(in[i]);
}

__global__ __launch_bounds__(256) void kF32ToE4(uint8_t* __restrict__ out,
                                                const float* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = e4m3FromF16Bits(f16Bits(in[i]));
}

__global__ __launch_bounds__(256) void kE4ToF32(float* __restrict__ out,
                                                const uint8_t* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = e4m3ToF32(in[i]);
}

__global__ __launch_bounds__(256) void kSiluF16(uint16_t* __restrict__ out,
                                                const uint16_t* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = f16Bits(mpCubicSilu(f16ToF32(in[i])));
}

__global__ __launch_bounds__(256) void kExpWeightF16(uint16_t* __restrict__ out,
                                                     const uint16_t* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = f16Bits(expWeight(f16ToF32(in[i])));
}

/* ---------------- GEMM ----------------
 * Column-on-x geometry: grid.x covers columns, grid.y covers rows
 * (launch2D and the device tests swapped to match). */

__global__ __launch_bounds__(256) void kGemmFp8(uint8_t* __restrict__ out,
                                                const uint8_t* __restrict__ a,
                                                const uint8_t* __restrict__ w,
                                                const float* __restrict__ initial, int contract,
                                                int m, int k, int n, int partition) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  /* The seed is the residual-times-scale product, composed on the host or by
   * a seed kernel and uploaded (an exact f32 product of two halves). */
  float seed = initial ? initial[(size_t)row * n + col] : 0.0f;
  float value;
  if (contract == NR_SM30_CONTRACT_CANONICAL) {
    value = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(a + (size_t)row * k, w, (uint32_t)k,
                                                       (uint32_t)n, (uint32_t)col, seed, partition);
    out[(size_t)row * n + col] = e4m3FromF16Bits(f16Bits(value));
  } else {
    value = gemmFp8Element<NR_SM30_CONTRACT_BROWSER_V1>(a + (size_t)row * k, w, (uint32_t)k,
                                                        (uint32_t)n, (uint32_t)col, seed, partition);
    out[(size_t)row * n + col] = e4m3CodeNearestBrowser(value);
  }
}

__global__ __launch_bounds__(256) void kGemmFp8F16Out(uint16_t* __restrict__ out,
                                                      const uint8_t* __restrict__ a,
                                                      const uint8_t* __restrict__ w, int contract,
                                                      int m, int k, int n) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  float value;
  if (contract == NR_SM30_CONTRACT_CANONICAL) {
    value = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(a + (size_t)row * k, w, (uint32_t)k,
                                                       (uint32_t)n, (uint32_t)col, 0.0f, 0);
    out[(size_t)row * n + col] = f16Bits(value);
  } else {
    value = gemmFp8Element<NR_SM30_CONTRACT_BROWSER_V1>(a + (size_t)row * k, w, (uint32_t)k,
                                                        (uint32_t)n, (uint32_t)col, 0.0f, 0);
    out[(size_t)row * n + col] = halfRtzBits(value);
  }
}

/* Composes the scaled-skip seed on device: residual (f16 codes) times scale
 * (f16 codes), an exact f32 product of two halves. */
__global__ __launch_bounds__(256) void kSeedScaleF16(float* __restrict__ out,
                                                     const uint16_t* __restrict__ residual,
                                                     const uint16_t* __restrict__ scale,
                                                     size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = f16ToF32(residual[i]) * f16ToF32(scale[i]);
}

/* f16-code A operand -> E4-code output (the adapter's quantize stage). */
__global__ __launch_bounds__(256) void kF16ToE4(uint8_t* __restrict__ out,
                                                const uint16_t* __restrict__ in, size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) out[i] = e4m3FromF16Bits(in[i]);
}

/* f32 A operand variant of the F24 f16 GEMM (the 16->32 input adapter: its A
 * operand is the raw f32 feature rows). Same arithmetic as gemmF16Element. */
__global__ __launch_bounds__(256) void kGemmF16F32In(uint16_t* __restrict__ out,
                                                     const float* __restrict__ a,
                                                     const uint16_t* __restrict__ w, int m, int k,
                                                     int n) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  float value = 0.0f;
  for (uint32_t base = 0; base < (uint32_t)k; base += 8) {
    float da[8], db[8];
    NR_SM30_UNROLL
    for (uint32_t i = 0; i < 8; ++i) {
      da[i] = roundF16(a[(size_t)row * k + base + i]);
      db[i] = f16ToF32(w[(size_t)(base + i) * n + col]);
    }
    value = adaF16Fdpa8(da, db, 8, value);
  }
  out[(size_t)row * n + col] = f16Bits(value);
}

/* FFN expand fused stage: F13 GEMM + cubic SiLU + E4 publication. */
__global__ __launch_bounds__(256) void kGemmFp8SiluE4(uint8_t* __restrict__ out,
                                                      const uint8_t* __restrict__ a,
                                                      const uint8_t* __restrict__ w, int contract,
                                                      int m, int k, int n) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  float value;
  if (contract == NR_SM30_CONTRACT_CANONICAL) {
    value = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(a + (size_t)row * k, w, (uint32_t)k,
                                                       (uint32_t)n, (uint32_t)col, 0.0f, 0);
    out[(size_t)row * n + col] = e4m3FromF16Bits(f16Bits(mpCubicSilu(value)));
  } else {
    value = gemmFp8Element<NR_SM30_CONTRACT_BROWSER_V1>(a + (size_t)row * k, w, (uint32_t)k,
                                                        (uint32_t)n, (uint32_t)col, 0.0f, 0);
    out[(size_t)row * n + col] = e4m3CodeSiluBrowser(value);
  }
}

/* FFN contract fused stage: F13 GEMM with seed, dual publication (raw f16 and
 * E4) in one pass, exactly as the graph consumes both. */
__global__ __launch_bounds__(256) void kGemmFp8DualOut(uint16_t* __restrict__ rawOut,
                                                       uint8_t* __restrict__ e4Out,
                                                       const uint8_t* __restrict__ a,
                                                       const uint8_t* __restrict__ w,
                                                       const float* __restrict__ initial,
                                                       int contract, int m, int k, int n) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  float seed = initial ? initial[(size_t)row * n + col] : 0.0f;
  float value;
  if (contract == NR_SM30_CONTRACT_CANONICAL) {
    value = gemmFp8Element<NR_SM30_CONTRACT_CANONICAL>(a + (size_t)row * k, w, (uint32_t)k,
                                                       (uint32_t)n, (uint32_t)col, seed, 0);
    rawOut[(size_t)row * n + col] = f16Bits(value);
    e4Out[(size_t)row * n + col] = e4m3FromF16Bits(f16Bits(value));
  } else {
    value = gemmFp8Element<NR_SM30_CONTRACT_BROWSER_V1>(a + (size_t)row * k, w, (uint32_t)k,
                                                        (uint32_t)n, (uint32_t)col, seed, 0);
    rawOut[(size_t)row * n + col] = halfRtzBits(value);
    e4Out[(size_t)row * n + col] = e4m3CodeNearestBrowser(value);
  }
}

/* Window cosine normalization for a whole token field: input qkv f16 codes
 * [tokens][96], output normalized E4 codes [tokens][96], head 0 scale. */
__global__ __launch_bounds__(256) void kNormalizeBlock(uint8_t* __restrict__ out,
                                                       const uint16_t* __restrict__ qkv,
                                                       float scale, size_t tokens) {
  size_t token = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (token >= tokens) return;
  float row[96];
  for (int c = 0; c < 96; ++c) row[c] = f16ToF32(qkv[token * 96 + c]);
  float normalized[96];
  windowNormalize(row, 0, scale, normalized);
  for (int c = 0; c < 96; ++c) out[token * 96 + c] = e4m3FromF16Bits(f16Bits(normalized[c]));
}

__global__ __launch_bounds__(256) void kGemmF16(uint16_t* __restrict__ out,
                                                const uint16_t* __restrict__ a,
                                                const uint16_t* __restrict__ w, int m, int k,
                                                int n) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  /* The F24 chain consumes 8 products at a time; decode A codes to floats on
   * the fly (exact, so the explicit roundF16 is the identity the contract
   * wants) to keep the register footprint flat. The loop body is the same
   * arithmetic as gemmF16Element. */
  float value = 0.0f;
  for (uint32_t base = 0; base < (uint32_t)k; base += 8) {
    float da[8], db[8];
    NR_SM30_UNROLL
    for (uint32_t i = 0; i < 8; ++i) {
      da[i] = roundF16(f16ToF32(a[(size_t)row * k + base + i]));
      db[i] = f16ToF32(w[(size_t)(base + i) * n + col]);
    }
    value = adaF16Fdpa8(da, db, 8, value);
  }
  out[(size_t)row * n + col] = f16Bits(value);
}

__global__ __launch_bounds__(256) void kGemmF32(float* __restrict__ out,
                                                const float* __restrict__ a,
                                                const float* __restrict__ w, int m, int k, int n) {
  int col = blockIdx.x * blockDim.x + threadIdx.x;
  int row = blockIdx.y * blockDim.y + threadIdx.y;
  if (row >= m || col >= n) return;
  float sum = 0.0f;
  for (int i = 0; i < k; ++i) sum += a[(size_t)row * k + i] * w[(size_t)i * n + col];
  out[(size_t)row * n + col] = sum;
}

/* ---------------- shape / fusion ---------------- */

__global__ __launch_bounds__(128) void kPool2x2F16(uint16_t* __restrict__ out,
                                                   const uint16_t* __restrict__ in, int iw, int ih,
                                                   int ow, int oh, int channels) {
  int oy = blockIdx.y * blockDim.y + threadIdx.y;
  int ox = blockIdx.x * blockDim.x + threadIdx.x;
  int c = blockIdx.z * blockDim.z + threadIdx.z;
  if (ox >= ow || oy >= oh || c >= channels) return;
  /* One window row at a time, the publication order of the upstream pool. */
  int ix0 = ox * 2, iy0 = oy * 2;
  float a = f16ToF32(in[((size_t)(iy0)*iw + ix0) * channels + c]);
  float b = f16ToF32(in[((size_t)(iy0)*iw + ix0 + 1) * channels + c]);
  float d = f16ToF32(in[((size_t)(iy0 + 1) * iw + ix0) * channels + c]);
  float e = f16ToF32(in[((size_t)(iy0 + 1) * iw + ix0 + 1) * channels + c]);
  float sum = addF16(addF16(a, b), addF16(d, e));
  /* sum is a published half; the *0.25 step is the fourth rounding. */
  out[((size_t)oy * ow + ox) * channels + c] = f16Bits(sum * 0.25f);
}

__global__ __launch_bounds__(256) void kUpsampleMergeF16(uint16_t* __restrict__ out,
                                                         const uint16_t* __restrict__ projection,
                                                         const uint16_t* __restrict__ skip,
                                                         const uint16_t* __restrict__ scale,
                                                         size_t n) {
  size_t i = (size_t)blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    /* fma(skip, scale, projection), one FMA, one half publication. */
    float merged = roundF16(fmaf(f16ToF32(skip[i]), f16ToF32(scale[i]), f16ToF32(projection[i])));
    out[i] = f16Bits(merged);
  }
}

/* ---------------- window attention ----------------
 * One 64-thread block per (window, head). The window tile's K|V values are
 * decoded into shared memory (2 x 64 x 32 floats = 16 KiB), zero-padded for
 * out-of-field keys; each thread then runs the exact per-query arithmetic
 * (window.cuh) for its own query row. */

__global__ __launch_bounds__(64) void kWindowAttention(uint8_t* __restrict__ out,
                                                       const uint8_t* __restrict__ qkv,
                                                       const uint16_t* __restrict__ prior,
                                                       float scale, int width, int height,
                                                       int head) {
  __shared__ float keysShared[64 * 32];
  __shared__ float valuesShared[64 * 32];

  int windowX = (blockIdx.x % ((width + 7) / 8)) * 8;
  int windowY = (blockIdx.x / ((width + 7) / 8)) * 8;
  int queryLocal = threadIdx.x;
  int qx = windowX + (queryLocal & 7);
  int qy = windowY + (queryLocal >> 3);

  /* Stage this thread's key row (queryLocal doubles as the key index). */
  int kx = windowX + (queryLocal & 7), ky = windowY + (queryLocal >> 3);
  bool validKey = kx >= 0 && ky >= 0 && kx < width && ky < height;
  const uint32_t stride3 = 96;  /* channels=32: the dense block layout */
  const uint32_t headBase = (uint32_t)head * 96;
  for (int c = 0; c < 32; ++c) {
    float kValue = 0.0f, vValue = 0.0f;
    if (validKey) {
      size_t token = (size_t)ky * width + kx;
      kValue = decodeE4Gemm(qkv[token * stride3 + headBase + 32 + c]);
      vValue = decodeE4Gemm(qkv[token * stride3 + headBase + 64 + c]);
    }
    keysShared[queryLocal * 32 + c] = kValue;
    valuesShared[queryLocal * 32 + c] = vValue;
  }
  __syncthreads();

  bool validQuery = qx >= 0 && qy >= 0 && qx < width && qy < height;
  if (!validQuery) return;  /* out-of-field queries have no output row; the
                               full padded field used by block 0 never
                               produces them (dims are multiples of 8) */
  float q[32];
  size_t token = (size_t)qy * width + qx;
  for (int c = 0; c < 32; ++c) q[c] = decodeE4Gemm(qkv[token * stride3 + headBase + c]);
  windowQueryAttend(q, keysShared, valuesShared, prior, (uint32_t)queryLocal,
                    out + token * 32);
}

}  // namespace nrsm30
