/* OpenDLSS-NR CUDA SM30 compatibility backend — C ABI, version 1.
 *
 * Standalone legacy-GPU backend for NVIDIA Kepler (compute capability 3.0),
 * compiled with a pinned CUDA 10.1.x toolchain for compute_30/sm_30 (the
 * terminal toolkit generation supporting CC 3.0; CUDA 11 dropped it). It is
 * independent of the Vulkan renderer and of the SM75 browser-compat port
 * (upstream PR #6): no symbol, type or policy is shared with it.
 *
 * Numerical stance: the primary contract is the canonical upstream contract
 * (docs/numerics.md at the upstream root): every value that crosses a kernel
 * boundary is rounded to IEEE binary16 first and then to E4M3FN from the half,
 * RNE at both steps, saturation at +-448, NaN publishing as +0, sign of zero
 * preserved. The F13/F24 fixed-point accumulation chains are reproduced
 * exactly on FP32 hardware. A secondary, separately-labeled mode reproduces
 * the observed browser-compat-v1 behaviour (FP32 between 16-product groups,
 * RTZ final publication, direct f32->E4 quantization) so the two contracts can
 * be compared against their respective oracles.
 *
 * Conventions:
 *  - All functions are synchronous: an operator enqueues its kernel and waits.
 *  - Tensor pointers are device pointers obtained from nr_sm30_alloc, except
 *    where a parameter is explicitly a host buffer (upload/download and the
 *    *Host variants of helpers).
 *  - Half values are stored as IEEE binary16 bit patterns (uint16_t), never
 *    as __half: the rounding contract is implemented in software and does not
 *    depend on hardware half support.
 *  - E4M3 values are stored as their 8-bit codes (uint8_t).
 *  - Every entry point returns an int status: 0 = NR_SM30_OK, negative values
 *    are errors (see nr_sm30_status_name). nr_sm30_last_error(ctx) returns a
 *    human-readable message for the most recent failure on that context.
 *  - The ABI is stable at version 1; new entry points are appended, existing
 *    signatures and semantics do not change.
 */
#ifndef NR_CUDA_SM30_H
#define NR_CUDA_SM30_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NR_SM30_ABI_VERSION 1u

/* Status codes (returned by every entry point). */
enum {
  NR_SM30_OK = 0,
  NR_SM30_ERROR_INVALID_ARGUMENT = -1,
  NR_SM30_ERROR_NO_DEVICE = -2,
  NR_SM30_ERROR_UNSUPPORTED_DEVICE = -3,
  NR_SM30_ERROR_CUDA = -4,           /* cuda* API failure; see last error text */
  NR_SM30_ERROR_OUT_OF_MEMORY = -5,
  NR_SM30_ERROR_NOT_IMPLEMENTED = -6, /* operator missing in this build */
  NR_SM30_ERROR_ABI_MISMATCH = -7,
  NR_SM30_ERROR_MODEL = -8,          /* manifest/stage/layout failure */
  NR_SM30_STATUS_PENDING = 1,        /* asynchronous CUDA event has not completed */
};

/* Publication/accumulation contract selector for the F13 GEMM operators.
 * Mirrors the enum in src/numeric/num_core.cuh (same guard). */
#ifndef NR_SM30_CONTRACT_ENUM_DEFINED
#define NR_SM30_CONTRACT_ENUM_DEFINED
enum {
  NR_SM30_CONTRACT_CANONICAL = 0,    /* roundF16 after every 16-product group;
                                        RNE half->E4M3 publication (upstream) */
  NR_SM30_CONTRACT_BROWSER_V1 = 1,   /* FP32 between groups; RTZ final half;
                                        direct f32->E4 (observed browser) */
};
#endif  /* NR_SM30_CONTRACT_ENUM_DEFINED */

/* ---------------- lifecycle and diagnostics ---------------- */

uint32_t nr_sm30_abi_version(void);
const char* nr_sm30_status_name(int status);

int nr_sm30_device_count(int* count);
/* Requires a current GL context; returns CUDA devices associated with it. */
int nr_sm30_gl_device_count(int* count, int* ordinals, int capacity);
/* major/minor are the compute capability of `ordinal` (e.g. 3, 0 for GT 650M). */
int nr_sm30_device_info(int ordinal, int* major, int* minor, char* name, size_t nameCapacity);

int nr_sm30_context_create(void** result, int deviceOrdinal);
int nr_sm30_context_destroy(void* ctx);
/* Non-consuming preflight: returns NR_SM30_OK when ctx is a live SM30 context. */
int nr_sm30_check_context(void* ctx);
const char* nr_sm30_last_error(void* ctx);

/* Device memory: allocation is arena-backed; nr_sm30_mem_free returns the
 * block to the arena (no cudaFree in steady state). */
int nr_sm30_mem_alloc(void* ctx, void** p, size_t bytes);
int nr_sm30_mem_free(void* ctx, void* p);
int nr_sm30_mem_upload(void* ctx, void* dst, const void* host, size_t bytes);
int nr_sm30_mem_download(void* ctx, void* host, const void* src, size_t bytes);
int nr_sm30_mem_set(void* ctx, void* dst, int value, size_t bytes);
int nr_sm30_mem_usage(void* ctx, size_t* usedBytes, size_t* peakBytes);

int nr_sm30_sync(void* ctx);

/* ---------------- native CUDA/OpenGL PBO interop ----------------
 * Requires a current OpenGL context on the calling thread. GL fences are
 * polled by the engine with glClientWaitSync(timeout=0) before map; CUDA does
 * not import GLsync directly. After unmap, poll the returned CUDA event before
 * allowing OpenGL to consume the PBO again. flags uses cudaGraphicsRegisterFlags. */
int nr_sm30_gl_register_buffer(void* ctx, uint32_t glBuffer, unsigned int flags,
                               void** resource);
int nr_sm30_gl_unregister_buffer(void* ctx, void* resource);
int nr_sm30_gl_map_buffer(void* ctx, void* resource, void** devicePointer, size_t* bytes);
int nr_sm30_gl_unmap_buffer(void* ctx, void* resource, void** completionEvent);
int nr_sm30_gl_event_query(void* ctx, void* completionEvent);
int nr_sm30_gl_event_destroy(void* ctx, void* completionEvent);

/* ---------------- scalar conversion helpers (bulk, element count n) -------- */

int nr_sm30_f32_to_f16(void* ctx, uint16_t* out, const float* in, size_t n);
int nr_sm30_f16_to_f32(void* ctx, float* out, const uint16_t* in, size_t n);
int nr_sm30_f32_to_e4m3(void* ctx, uint8_t* out, const float* in, size_t n);
int nr_sm30_e4m3_to_f32(void* ctx, float* out, const uint8_t* in, size_t n);
/* SiLU over half bit patterns (out[i] = silu(in[i]), both f16 codes). */
int nr_sm30_silu_f16(void* ctx, uint16_t* out, const uint16_t* in, size_t n);
/* The attention exponential (bit trick) over half patterns. */
int nr_sm30_exp_weight_f16(void* ctx, uint16_t* out, const uint16_t* in, size_t n);

/* ---------------- GEMM operators ----------------
 * Row-major activations A[M,K], weights W[K,N], output out[M,N].
 *  - fp8: A holds E4M3 codes (already decoded-on-load with NaN->0), W holds
 *    E4M3 codes in plain [K][N] order with the K rows pre-swizzled by the
 *    inverse chained input index (see model_layout). `initial` seeds each
 *    output element with a residual value (may be null for zero seeds);
 *    `scale` (N elements, half patterns) multiplies the seed, matching the
 *    upstream scaled-skip publication. partition > 0 enables the split-K
 *    structure (K must be a multiple of it).
 *  - f16: A and W hold half patterns; F24 integer chain.
 *  - f32: plain FP32 multiply-add accumulation (documented utility op, NOT
 *    part of the numerical contract; used for budget/diagnostics).
 */
int nr_sm30_gemm_fp8(void* ctx, uint8_t* out, const uint8_t* a, const uint8_t* w,
                     const float* initialHost, const uint16_t* scaleHost,
                     int contract, int m, int k, int n, int partition);
int nr_sm30_gemm_f16(void* ctx, uint16_t* out, const uint16_t* a, const uint16_t* w,
                     int m, int k, int n);
int nr_sm30_gemm_f32(void* ctx, float* out, const float* a, const float* w,
                     int m, int k, int n);

/* ---------------- shape / fusion operators ---------------- */

/* Non-overlapping 2x2 pool with the upstream publication
 * ((a+b)+(c+d))*0.25 in half arithmetic. iw/ih are input, ow/oh output. */
int nr_sm30_pool_2x2_f16(void* ctx, uint16_t* out, const uint16_t* in,
                         int iw, int ih, int ow, int oh, int channels);
/* Upsample merge: out = fma(skip, scale, projection) per element. */
int nr_sm30_upsample_merge_f16(void* ctx, uint16_t* out, const uint16_t* projection,
                               const uint16_t* skip, const uint16_t* scale, size_t n);

/* Window attention for 8x8 windows, one head. in holds normalized Q|K|V
 * (E4M3 codes) as [tokens][channels*3]; prior is the f16 [64][64] attention
 * bias for this head (physical key order); scale is the learned f32 scale.
 * out receives attended E4M3 codes [tokens][channels]; out-of-field queries
 * publish +0 (their rows are zero) exactly like the upstream kernels. */
int nr_sm30_window_attention(void* ctx, uint8_t* out, const uint8_t* qkv,
                             const uint16_t* prior, const float* scaleHost,
                             int width, int height, int channels, int head);

/* Composite block-0 pipeline (input adapter -> FFN -> QKV -> window attention
 * -> projection), the integration proof for gate C4. featuresDevice is f32
 * [rows][16] on device with rows = fullWidth * fullHeight of the level-0
 * padded field; out receives E4 codes [rows][32]. width/height are the padded
 * field dimensions (multiples of 8). contract must be
 * NR_SM30_CONTRACT_CANONICAL in this build (the browser-v1 window nuances are
 * not fixture-pinned; see docs/arithmetic.md). capture != 0 additionally
 * downloads each stage's intermediate output into the host buffers of a
 * nr_sm30_block0_captures struct (each pointer may be null to skip it). */
struct nr_sm30_block0_captures {
  uint16_t* projectedFp16;   /* [rows][32] f16 codes  */
  uint8_t*  projected;       /* [rows][32] E4 codes   */
  uint8_t*  ffn;             /* [rows][128] E4 codes  */
  uint16_t* ffnResidual;     /* [rows][32] f16 codes  */
  uint8_t*  ffnQuantized;    /* [rows][32] E4 codes   */
  uint16_t* qkv;             /* [rows][96] f16 codes  */
  uint8_t*  normalized;      /* [rows][96] E4 codes   */
  uint8_t*  attended;        /* [rows][32] E4 codes   */
};
int nr_sm30_block0(void* ctx, uint8_t* out, const void* featuresDevice, const void* model,
                   int contract, int width, int height, struct nr_sm30_block0_captures* capture);

/* Model handle: loads manifest.json + stage files from a model directory on
 * the host, verifies SHA-256, re-layouts packed weights into plain matrices
 * and uploads them. opaque to the caller. */
int nr_sm30_model_load(void* ctx, void** model, const char* modelDirectory, int verifyHashes);
int nr_sm30_model_unload(void* ctx, void* model);
/* Sum of uploaded weight bytes and per-stage peak, for the VRAM budget check. */
int nr_sm30_model_memory(void* model, size_t* deviceBytes, size_t* hostBytes);

#ifdef __cplusplus
}  /* extern "C" */
#endif

#endif /* NR_CUDA_SM30_H */
