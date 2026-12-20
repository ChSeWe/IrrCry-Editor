/* C ABI implementation for the SM30 backend (include/nr_cuda_sm30.h).
 *
 * Synchronous v1 semantics: every operator enqueues its kernel(s) on the
 * context's stream and waits. Memory is arena-backed: allocations bump into
 * cudaMalloc segments tracked by the context; nr_sm30_mem_free returns the
 * block to a first-fit free list (no cudaFree in steady state). Usage and
 * peak tracking serve the gate-C3 VRAM budget check.
 *
 * The device model handle uploads the block-0 plain matrices once at load;
 * block-0 runs as a fixed launch sequence whose kernels share the portable
 * arithmetic cores with the host path, so device-vs-host fixture parity is a
 * bit-for-bit question, not a tolerance question.
 *
 * This translation unit must be compiled by nvcc (it contains kernel
 * launches); the port's CMake enforces that.
 */
#include "nr_cuda_sm30.h"

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <GL/gl.h>
#else
#  include <GL/gl.h>
#endif
#include <cuda_runtime.h>
#include <cuda_gl_interop.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "model/model_manifest.h"
#include "model/model_layout.h"
#include "kernels/sm30/kernels_sm30.cuh"
#include "numeric/num_core.cuh"

namespace {

struct Context {
  int device = -1;
  cudaStream_t stream = nullptr;
  struct Block {
    void* base = nullptr;
    size_t bytes = 0;
    bool free = true;
  };
  std::vector<Block> blocks;
  size_t usedBytes = 0, peakBytes = 0;
  std::string lastError;
};

inline void setLast(Context* ctx, const char* message) {
  if (ctx) ctx->lastError = message ? message : "";
}

inline void setLast(Context* ctx, const std::string& message) {
  if (ctx) ctx->lastError = message;
}

struct DeviceModel {
  nrsm30::HostModel* host = nullptr;
  /* Device buffers of the block-0 pipeline (plain layouts). */
  void* adapter = nullptr;    /* [16][32] f16 codes, paddedN = 32 */
  void* expand = nullptr;     /* [32][128] E4 */
  void* contract = nullptr;   /* [128][32] E4 */
  void* qkvW = nullptr;       /* [32][96] E4 */
  void* projection = nullptr; /* [32][32] E4 */
  void* prior = nullptr;      /* [64][64] f16 */
  void* ffnSkip = nullptr;    /* [32] f16 */
  void* attnSkip = nullptr;   /* [32] f16 */
  void* scale = nullptr;      /* 1 f32 */
  size_t deviceBytes = 0;
  size_t hostBytes = 0;
};

const char* kErrorNoContext = "context is null or not an SM30 context";

inline bool isDeviceSupported(const cudaDeviceProp& prop) { return prop.major == 3; }

inline bool ok(Context* ctx) { return ctx && ctx->device >= 0; }

/* Upload helper: host bytes -> a new arena allocation. */
int uploadNew(Context* ctx, void** dst, const void* host, size_t bytes) {
  int st = nr_sm30_mem_alloc(ctx, dst, bytes);
  if (st != NR_SM30_OK) return st;
  return nr_sm30_mem_upload(ctx, *dst, host, bytes);
}

}  // namespace

/* ---------------- lifecycle and diagnostics ---------------- */

uint32_t nr_sm30_abi_version(void) { return NR_SM30_ABI_VERSION; }

const char* nr_sm30_status_name(int status) {
  switch (status) {
    case NR_SM30_OK: return "ok";
    case NR_SM30_ERROR_INVALID_ARGUMENT: return "invalid argument";
    case NR_SM30_ERROR_NO_DEVICE: return "no CUDA device";
    case NR_SM30_ERROR_UNSUPPORTED_DEVICE: return "unsupported device (need compute capability 3.0)";
    case NR_SM30_ERROR_CUDA: return "CUDA runtime error";
    case NR_SM30_ERROR_OUT_OF_MEMORY: return "out of memory";
    case NR_SM30_ERROR_NOT_IMPLEMENTED: return "not implemented in this build";
    case NR_SM30_ERROR_ABI_MISMATCH: return "ABI version mismatch";
    case NR_SM30_ERROR_MODEL: return "model load or layout failure";
    case NR_SM30_STATUS_PENDING: return "pending";
    default: return "unknown status";
  }
}

int nr_sm30_device_count(int* count) {
  if (!count) return NR_SM30_ERROR_INVALID_ARGUMENT;
  int n = 0;
  cudaError_t error = cudaGetDeviceCount(&n);
  if (error != cudaSuccess && error != cudaErrorNoDevice) {
    *count = 0;
    return NR_SM30_ERROR_CUDA;
  }
  *count = n;
  return NR_SM30_OK;
}

int nr_sm30_gl_device_count(int* count, int* ordinals, int capacity) {
  if (!count || capacity < 0 || (capacity > 0 && !ordinals)) return NR_SM30_ERROR_INVALID_ARGUMENT;
  unsigned int found = 0;
  const unsigned int requested = capacity > 0 ? static_cast<unsigned int>(capacity) : 0u;
  cudaError_t error = cudaGLGetDevices(&found, ordinals, requested, cudaGLDeviceListCurrentFrame);
  if (error != cudaSuccess) { *count = 0; return NR_SM30_ERROR_CUDA; }
  *count = static_cast<int>(found);
  return NR_SM30_OK;
}

int nr_sm30_device_info(int ordinal, int* major, int* minor, char* name, size_t nameCapacity) {
  cudaDeviceProp prop;
  cudaError_t error = cudaGetDeviceProperties(&prop, ordinal);
  if (error != cudaSuccess) return NR_SM30_ERROR_NO_DEVICE;
  if (major) *major = prop.major;
  if (minor) *minor = prop.minor;
  if (name && nameCapacity) {
    std::strncpy(name, prop.name, nameCapacity - 1);
    name[nameCapacity - 1] = '\0';
  }
  return NR_SM30_OK;
}

int nr_sm30_context_create(void** result, int deviceOrdinal) {
  if (!result) return NR_SM30_ERROR_INVALID_ARGUMENT;
  Context* ctx = new Context();
  cudaError_t error = cudaSetDevice(deviceOrdinal);
  if (error != cudaSuccess) { delete ctx; return NR_SM30_ERROR_NO_DEVICE; }
  cudaDeviceProp prop;
  if (cudaGetDeviceProperties(&prop, deviceOrdinal) != cudaSuccess) {
    delete ctx;
    return NR_SM30_ERROR_NO_DEVICE;
  }
  if (!isDeviceSupported(prop)) { delete ctx; return NR_SM30_ERROR_UNSUPPORTED_DEVICE; }
  if (cudaStreamCreate(&ctx->stream) != cudaSuccess) { delete ctx; return NR_SM30_ERROR_CUDA; }
  ctx->device = deviceOrdinal;
  *result = ctx;
  return NR_SM30_OK;
}

int nr_sm30_context_destroy(void* handle) {
  Context* ctx = (Context*)handle;
  if (!ctx) return NR_SM30_OK;
  if (ctx->stream) cudaStreamDestroy(ctx->stream);
  for (Context::Block& block : ctx->blocks) {
    if (block.base) cudaFree(block.base);
  }
  delete ctx;
  return NR_SM30_OK;
}

int nr_sm30_check_context(void* handle) {
  Context* ctx = (Context*)handle;
  return ok(ctx) ? NR_SM30_OK : NR_SM30_ERROR_INVALID_ARGUMENT;
}

const char* nr_sm30_last_error(void* handle) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx)) return kErrorNoContext;
  return ctx->lastError.c_str();
}

/* ---------------- memory ---------------- */

int nr_sm30_mem_alloc(void* handle, void** p, size_t bytes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !p || !bytes) return NR_SM30_ERROR_INVALID_ARGUMENT;
  *p = nullptr;
  /* first-fit reuse */
  for (Context::Block& block : ctx->blocks) {
    if (block.free && block.bytes >= bytes) {
      block.free = false;
      *p = block.base;
      ctx->usedBytes += block.bytes;
      if (ctx->usedBytes > ctx->peakBytes) ctx->peakBytes = ctx->usedBytes;
      return NR_SM30_OK;
    }
  }
  void* base = nullptr;
  if (cudaMalloc(&base, bytes) != cudaSuccess) return NR_SM30_ERROR_OUT_OF_MEMORY;
  Context::Block block{base, bytes, false};
  ctx->blocks.push_back(block);
  ctx->usedBytes += bytes;
  if (ctx->usedBytes > ctx->peakBytes) ctx->peakBytes = ctx->usedBytes;
  *p = base;
  return NR_SM30_OK;
}

int nr_sm30_mem_free(void* handle, void* p) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !p) return NR_SM30_ERROR_INVALID_ARGUMENT;
  for (Context::Block& block : ctx->blocks) {
    if (block.base == p && !block.free) {
      block.free = true;
      ctx->usedBytes -= block.bytes;
      return NR_SM30_OK;
    }
  }
  setLast(ctx, "mem_free: pointer is not an active arena block");
  return NR_SM30_ERROR_INVALID_ARGUMENT;
}

int nr_sm30_mem_upload(void* handle, void* dst, const void* host, size_t bytes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !dst || !host) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaMemcpyAsync(dst, host, bytes, cudaMemcpyHostToDevice, ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

int nr_sm30_mem_download(void* handle, void* host, const void* src, size_t bytes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !host || !src) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaMemcpyAsync(host, src, bytes, cudaMemcpyDeviceToHost, ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

int nr_sm30_mem_set(void* handle, void* dst, int value, size_t bytes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !dst) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaMemsetAsync(dst, value, bytes, ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

int nr_sm30_mem_usage(void* handle, size_t* usedBytes, size_t* peakBytes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx)) return NR_SM30_ERROR_INVALID_ARGUMENT;
  if (usedBytes) *usedBytes = ctx->usedBytes;
  if (peakBytes) *peakBytes = ctx->peakBytes;
  return NR_SM30_OK;
}

/* ---------------- native CUDA/OpenGL PBO interop ---------------- */

int nr_sm30_gl_register_buffer(void* handle, uint32_t glBuffer, unsigned int flags,
                               void** resource) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || glBuffer == 0 || !resource) return NR_SM30_ERROR_INVALID_ARGUMENT;
  *resource = nullptr;
  cudaError_t error = cudaSetDevice(ctx->device);
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  cudaGraphicsResource_t registered = nullptr;
  error = cudaGraphicsGLRegisterBuffer(
      &registered, static_cast<GLuint>(glBuffer),
      static_cast<cudaGraphicsRegisterFlags>(flags));
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  *resource = reinterpret_cast<void*>(registered);
  return NR_SM30_OK;
}

int nr_sm30_gl_unregister_buffer(void* handle, void* resource) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !resource) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaSetDevice(ctx->device);
  if (error == cudaSuccess) error = cudaGraphicsUnregisterResource(
      reinterpret_cast<cudaGraphicsResource_t>(resource));
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

int nr_sm30_gl_map_buffer(void* handle, void* resource, void** devicePointer, size_t* bytes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !resource || !devicePointer || !bytes) return NR_SM30_ERROR_INVALID_ARGUMENT;
  *devicePointer = nullptr; *bytes = 0;
  cudaError_t error = cudaSetDevice(ctx->device);
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  auto graphicsResource = reinterpret_cast<cudaGraphicsResource_t>(resource);
  error = cudaGraphicsMapResources(1, &graphicsResource, ctx->stream);
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  error = cudaGraphicsResourceGetMappedPointer(devicePointer, bytes, graphicsResource);
  if (error != cudaSuccess) {
    cudaGraphicsUnmapResources(1, &graphicsResource, ctx->stream);
    ctx->lastError = cudaGetErrorString(error);
    return NR_SM30_ERROR_CUDA;
  }
  return NR_SM30_OK;
}

int nr_sm30_gl_unmap_buffer(void* handle, void* resource, void** completionEvent) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !resource || !completionEvent) return NR_SM30_ERROR_INVALID_ARGUMENT;
  *completionEvent = nullptr;
  cudaError_t error = cudaSetDevice(ctx->device);
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  auto graphicsResource = reinterpret_cast<cudaGraphicsResource_t>(resource);
  cudaEvent_t event = nullptr;
  error = cudaEventCreateWithFlags(&event, cudaEventDisableTiming);
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  error = cudaGraphicsUnmapResources(1, &graphicsResource, ctx->stream);
  if (error != cudaSuccess) {
    cudaEventDestroy(event);
    ctx->lastError = cudaGetErrorString(error);
    return NR_SM30_ERROR_CUDA;
  }
  error = cudaEventRecord(event, ctx->stream);
  if (error != cudaSuccess) {
    // The resource is already unmapped. Make teardown safe by completing the
    // stream synchronously and report an already-complete hand-off (no event).
    const cudaError_t syncError = cudaStreamSynchronize(ctx->stream);
    cudaEventDestroy(event);
    if (syncError != cudaSuccess) { ctx->lastError = cudaGetErrorString(syncError); return NR_SM30_ERROR_CUDA; }
    *completionEvent = nullptr;
    return NR_SM30_OK;
  }
  *completionEvent = reinterpret_cast<void*>(event);
  return NR_SM30_OK;
}

int nr_sm30_gl_event_query(void* handle, void* completionEvent) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !completionEvent) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaSetDevice(ctx->device);
  if (error == cudaSuccess) error = cudaEventQuery(reinterpret_cast<cudaEvent_t>(completionEvent));
  if (error == cudaSuccess) return NR_SM30_OK;
  if (error == cudaErrorNotReady) return NR_SM30_STATUS_PENDING;
  ctx->lastError = cudaGetErrorString(error);
  return NR_SM30_ERROR_CUDA;
}

int nr_sm30_gl_event_destroy(void* handle, void* completionEvent) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !completionEvent) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaSetDevice(ctx->device);
  if (error == cudaSuccess) error = cudaEventDestroy(reinterpret_cast<cudaEvent_t>(completionEvent));
  if (error != cudaSuccess) { ctx->lastError = cudaGetErrorString(error); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

int nr_sm30_sync(void* handle) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx)) return NR_SM30_ERROR_INVALID_ARGUMENT;
  cudaError_t error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

/* ---------------- bulk conversions ---------------- */

namespace {
template <class Kernel, class... Args>
int launch1D(Context* ctx, Kernel kernel, size_t n, Args... args) {
  if (!ok(ctx)) return NR_SM30_ERROR_INVALID_ARGUMENT;
  const int block = 256;
  size_t grid = (n + block - 1) / block;
  kernel<<<(unsigned)grid, block, 0, ctx->stream>>>(args...);
  cudaError_t error = cudaGetLastError();
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}
template <class Kernel, class... Args>
int launch2D(Context* ctx, Kernel kernel, int rows, int cols, Args... args) {
  if (!ok(ctx)) return NR_SM30_ERROR_INVALID_ARGUMENT;
  dim3 block(16, 16);
  /* Retuned geometry: columns ride the x lane so warp lanes cover consecutive
   * output columns - the [K][N] weight reads and [M][N] output writes
   * coalesce, the activation byte per k-step is a same-address broadcast. */
  dim3 grid((unsigned)((cols + 15) / 16), (unsigned)((rows + 15) / 16));
  kernel<<<grid, block, 0, ctx->stream>>>(args...);
  cudaError_t error = cudaGetLastError();
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}
}  // namespace

int nr_sm30_f32_to_f16(void* handle, uint16_t* out, const float* in, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kF32ToF16, n, out, in, n);
}
int nr_sm30_f16_to_f32(void* handle, float* out, const uint16_t* in, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kF16ToF32, n, out, in, n);
}
int nr_sm30_f32_to_e4m3(void* handle, uint8_t* out, const float* in, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kF32ToE4, n, out, in, n);
}
int nr_sm30_e4m3_to_f32(void* handle, float* out, const uint8_t* in, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kE4ToF32, n, out, in, n);
}
int nr_sm30_silu_f16(void* handle, uint16_t* out, const uint16_t* in, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kSiluF16, n, out, in, n);
}
int nr_sm30_exp_weight_f16(void* handle, uint16_t* out, const uint16_t* in, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kExpWeightF16, n, out, in, n);
}

/* ---------------- GEMM ---------------- */

int nr_sm30_gemm_fp8(void* handle, uint8_t* out, const uint8_t* a, const uint8_t* w,
                     const float* initialHost, const uint16_t* scaleHost, int contract, int m,
                     int k, int n, int partition) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !out || !a || !w || m <= 0 || k <= 0 || n <= 0 || k % 32 || n % 16 ||
      (partition && (partition % 16 || k % partition)))
    return NR_SM30_ERROR_INVALID_ARGUMENT;
  /* Compose the seed host-side (residual * scale is an exact f32 product). */
  void* seedDevice = nullptr;
  if (initialHost || scaleHost) {
    std::vector<float> seed((size_t)m * n, 0.0f);
    if (initialHost) {
      for (size_t i = 0; i < seed.size(); ++i) seed[i] = initialHost[i];
    }
    if (scaleHost) {
      for (int col = 0; col < n; ++col) {
        float scale = nrsm30::f16ToF32(scaleHost[col]);
        if (initialHost) {
          for (int row = 0; row < m; ++row) seed[(size_t)row * n + col] *= scale;
        }
      }
    }
    int st = uploadNew(ctx, &seedDevice, seed.data(), seed.size() * sizeof(float));
    if (st != NR_SM30_OK) return st;
  }
  int st = launch2D(ctx, nrsm30::kGemmFp8, m, n, (uint8_t*)out, (const uint8_t*)a,
                    (const uint8_t*)w, (const float*)seedDevice, contract, m, k, n, partition);
  if (seedDevice) nr_sm30_mem_free(ctx, seedDevice);
  return st;
}

int nr_sm30_gemm_f16(void* handle, uint16_t* out, const uint16_t* a, const uint16_t* w, int m,
                     int k, int n) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !out || !a || !w || m <= 0 || k <= 0 || n <= 0 || k % 8)
    return NR_SM30_ERROR_INVALID_ARGUMENT;
  return launch2D(ctx, nrsm30::kGemmF16, m, n, out, a, w, m, k, n);
}

int nr_sm30_gemm_f32(void* handle, float* out, const float* a, const float* w, int m, int k, int n) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !out || !a || !w || m <= 0 || k <= 0 || n <= 0)
    return NR_SM30_ERROR_INVALID_ARGUMENT;
  return launch2D(ctx, nrsm30::kGemmF32, m, n, out, a, w, m, k, n);
}

/* ---------------- shape / fusion ---------------- */

int nr_sm30_pool_2x2_f16(void* handle, uint16_t* out, const uint16_t* in, int iw, int ih, int ow,
                         int oh, int channels) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !out || !in || iw <= 0 || ih <= 0 || ow <= 0 || oh <= 0 || channels <= 0)
    return NR_SM30_ERROR_INVALID_ARGUMENT;
  dim3 block(16, 8, 1);
  dim3 grid((unsigned)((ow + 15) / 16), (unsigned)((oh + 7) / 8), (unsigned)channels);
  nrsm30::kPool2x2F16<<<grid, block, 0, ctx->stream>>>(out, in, iw, ih, ow, oh, channels);
  cudaError_t error = cudaGetLastError();
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

int nr_sm30_upsample_merge_f16(void* handle, uint16_t* out, const uint16_t* projection,
                               const uint16_t* skip, const uint16_t* scale, size_t n) {
  Context* ctx = (Context*)handle;
  return launch1D(ctx, nrsm30::kUpsampleMergeF16, n, out, projection, skip, scale, n);
}

int nr_sm30_window_attention(void* handle, uint8_t* out, const uint8_t* qkv, const uint16_t* prior,
                             const float* scaleHost, int width, int height, int channels, int head) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !out || !qkv || !prior || !scaleHost || width <= 0 || height <= 0 ||
      channels != 32 || head != 0)
    return NR_SM30_ERROR_INVALID_ARGUMENT;  /* v1 covers the dense 32-channel block */
  int windows = ((width + 7) / 8) * ((height + 7) / 8);
  float scale = *scaleHost;
  nrsm30::kWindowAttention<<<dim3((unsigned)windows), dim3(64), 0, ctx->stream>>>(
      out, qkv, prior, scale, width, height, head);
  cudaError_t error = cudaGetLastError();
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  error = cudaStreamSynchronize(ctx->stream);
  if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); return NR_SM30_ERROR_CUDA; }
  return NR_SM30_OK;
}

/* ---------------- model handle ---------------- */

int nr_sm30_model_load(void* handle, void** model, const char* modelDirectory, int verifyHashes) {
  Context* ctx = (Context*)handle;
  if (!ok(ctx) || !model || !modelDirectory) return NR_SM30_ERROR_INVALID_ARGUMENT;
  DeviceModel* deviceModel = new DeviceModel();
  try {
    deviceModel->host = new nrsm30::HostModel(modelDirectory, verifyHashes != 0);
    const nrsm30::TensorRecord& block0 = deviceModel->host->tensor(0);
    nrsm30::ByteSpan span = deviceModel->host->span(block0);
    nrsm30::ModelLayoutStats stats;
    uint32_t paddedN = 0;

    nrsm30::Block0Layout layout;
    std::vector<uint16_t> adapter = nrsm30::f16PlainMatrix(span, layout.inputAdapter, 16, 32, paddedN);
    std::vector<uint8_t> expand = nrsm30::fp8PlainMatrix(span, layout.expand, 32, 128, true, stats);
    std::vector<uint8_t> contract = nrsm30::fp8PlainMatrix(span, layout.contractWeights, 128, 32, true, stats);
    std::vector<uint8_t> qkv = nrsm30::fp8PlainMatrix(span, layout.qkv, 32, 96, true, stats);
    std::vector<uint8_t> projection = nrsm30::fp8PlainMatrix(span, layout.projection, 32, 32, true, stats);
    std::vector<uint16_t> prior = nrsm30::relativePrior(span, layout.relative, 1);
    std::vector<uint16_t> ffnSkip(64, 0);
    for (int c = 0; c < 32; ++c) ffnSkip[c] = nrsm30::auxHalf(span, layout.ffnCosSkip, c);
    std::vector<uint16_t> attnSkip(64, 0);
    for (int c = 0; c < 32; ++c) attnSkip[c] = nrsm30::auxHalf(span, layout.attnCosSkip, c);
    float attentionScale = nrsm30::auxF32(span, layout.scale);

    size_t bytes = 0;
    int st;
    st = uploadNew(ctx, &deviceModel->adapter, adapter.data(), adapter.size() * 2);
    if (st) throw std::runtime_error("upload adapter");
    bytes += adapter.size() * 2;
    st = uploadNew(ctx, &deviceModel->expand, expand.data(), expand.size());
    if (st) throw std::runtime_error("upload expand");
    bytes += expand.size();
    st = uploadNew(ctx, &deviceModel->contract, contract.data(), contract.size());
    if (st) throw std::runtime_error("upload contract");
    bytes += contract.size();
    st = uploadNew(ctx, &deviceModel->qkvW, qkv.data(), qkv.size());
    if (st) throw std::runtime_error("upload qkv");
    bytes += qkv.size();
    st = uploadNew(ctx, &deviceModel->projection, projection.data(), projection.size());
    if (st) throw std::runtime_error("upload projection");
    bytes += projection.size();
    st = uploadNew(ctx, &deviceModel->prior, prior.data(), prior.size() * 2);
    if (st) throw std::runtime_error("upload prior");
    bytes += prior.size() * 2;
    st = uploadNew(ctx, &deviceModel->ffnSkip, ffnSkip.data(), 64 * 2);
    if (st) throw std::runtime_error("upload ffn skip");
    bytes += 64 * 2;
    st = uploadNew(ctx, &deviceModel->attnSkip, attnSkip.data(), 64 * 2);
    if (st) throw std::runtime_error("upload attn skip");
    bytes += 64 * 2;
    st = uploadNew(ctx, &deviceModel->scale, &attentionScale, 4);
    if (st) throw std::runtime_error("upload scale");
    bytes += 4;
    deviceModel->deviceBytes = bytes;
    deviceModel->hostBytes = (size_t)block0.byteLength;
    *model = deviceModel;
    return NR_SM30_OK;
  } catch (const std::exception& error) {
    setLast(ctx, std::string("model load: ") + error.what());
    nr_sm30_model_unload(ctx, deviceModel);
    return NR_SM30_ERROR_MODEL;
  }
}

int nr_sm30_model_unload(void* handle, void* model) {
  Context* ctx = (Context*)handle;
  DeviceModel* deviceModel = (DeviceModel*)model;
  if (!deviceModel) return NR_SM30_OK;
  if (ok(ctx)) {
    void* buffers[] = {deviceModel->adapter, deviceModel->expand,     deviceModel->contract,
                       deviceModel->qkvW,    deviceModel->projection, deviceModel->prior,
                       deviceModel->ffnSkip, deviceModel->attnSkip,   deviceModel->scale};
    for (void* buffer : buffers)
      if (buffer) nr_sm30_mem_free(ctx, buffer);
  }
  delete deviceModel->host;
  delete deviceModel;
  return NR_SM30_OK;
}

int nr_sm30_model_memory(void* model, size_t* deviceBytes, size_t* hostBytes) {
  DeviceModel* deviceModel = (DeviceModel*)model;
  if (!deviceModel) return NR_SM30_ERROR_INVALID_ARGUMENT;
  if (deviceBytes) *deviceBytes = deviceModel->deviceBytes;
  if (hostBytes) *hostBytes = deviceModel->hostBytes;
  return NR_SM30_OK;
}

/* ---------------- block 0 ---------------- */

int nr_sm30_block0(void* handle, uint8_t* out, const void* featuresDevice, const void* modelHandle,
                   int contract, int width, int height, nr_sm30_block0_captures* capture) {
  Context* ctx = (Context*)handle;
  DeviceModel* deviceModel = (DeviceModel*)modelHandle;
  if (!ok(ctx) || !out || !featuresDevice || !deviceModel || !deviceModel->host)
    return NR_SM30_ERROR_INVALID_ARGUMENT;
  if (width <= 0 || height <= 0 || width % 8 || height % 8)
    return NR_SM30_ERROR_INVALID_ARGUMENT;
  if (contract != NR_SM30_CONTRACT_CANONICAL) {
    setLast(ctx,
            "block0: browser-v1 mode is host-test-only in this build (window RTZ nuances are "
            "not fixture-pinned; see docs/arithmetic.md)");
    return NR_SM30_ERROR_NOT_IMPLEMENTED;
  }
  const size_t rows = (size_t)width * (size_t)height;

  void* projectedFp16 = nullptr; /* rows*32 f16 */
  void* projected = nullptr;     /* rows*32 E4  */
  void* ffn = nullptr;           /* rows*128 E4 */
  void* ffnResidual = nullptr;   /* rows*32 f16 */
  void* ffnQuantized = nullptr;  /* rows*32 E4  */
  void* qkv = nullptr;           /* rows*96 f16 */
  void* normalized = nullptr;    /* rows*96 E4  */
  void* attended = nullptr;      /* rows*32 E4  */
  void* seed = nullptr;          /* rows*32 f32 */
  int status = NR_SM30_OK;

  auto alloc = [&](void** p, size_t bytes) -> int {
    int st = nr_sm30_mem_alloc(ctx, p, bytes);
    if (st != NR_SM30_OK) setLast(ctx, "block0: arena allocation failed");
    return st;
  };
  if (alloc(&projectedFp16, rows * 32 * 2) || alloc(&projected, rows * 32) ||
      alloc(&ffn, rows * 128) || alloc(&ffnResidual, rows * 32 * 2) ||
      alloc(&ffnQuantized, rows * 32) || alloc(&qkv, rows * 96 * 2) ||
      alloc(&normalized, rows * 96) || alloc(&attended, rows * 32) ||
      alloc(&seed, rows * 32 * 4)) {
    status = NR_SM30_ERROR_OUT_OF_MEMORY;
    goto cleanup;
  }

  /* 1: input adapter (f32 features -> f16 codes, F24 chain). */
  status = launch2D(ctx, nrsm30::kGemmF16F32In, (int)rows, 32, (uint16_t*)projectedFp16,
                    (const float*)featuresDevice, (const uint16_t*)deviceModel->adapter, (int)rows,
                    16, 32);
  if (status) goto cleanup;
  /* 2: adapter E4 publication. */
  status = launch1D(ctx, nrsm30::kF16ToE4, rows * 32, (uint8_t*)projected,
                    (const uint16_t*)projectedFp16, rows * 32);
  if (status) goto cleanup;
  /* 3: FFN expand + SiLU + E4. */
  status = launch2D(ctx, nrsm30::kGemmFp8SiluE4, (int)rows, 128, (uint8_t*)ffn,
                    (const uint8_t*)projected, (const uint8_t*)deviceModel->expand,
                    NR_SM30_CONTRACT_CANONICAL, (int)rows, 32, 128);
  if (status) goto cleanup;
  /* 4: FFN contract, seeded with the scaled raw-adapter skip; dual out. */
  status = launch1D(ctx, nrsm30::kSeedScaleF16, rows * 32, (float*)seed,
                    (const uint16_t*)projectedFp16, (const uint16_t*)deviceModel->ffnSkip,
                    rows * 32);
  if (status) goto cleanup;
  status = launch2D(ctx, nrsm30::kGemmFp8DualOut, (int)rows, 32, (uint16_t*)ffnResidual,
                    (uint8_t*)ffnQuantized, (const uint8_t*)ffn,
                    (const uint8_t*)deviceModel->contract, (const float*)seed,
                    NR_SM30_CONTRACT_CANONICAL, (int)rows, 128, 32);
  if (status) goto cleanup;
  /* 5: fused Q|K|V from the E4-published residual, f16 out. */
  status = launch2D(ctx, nrsm30::kGemmFp8F16Out, (int)rows, 96, (uint16_t*)qkv,
                    (const uint8_t*)ffnQuantized, (const uint8_t*)deviceModel->qkvW,
                    NR_SM30_CONTRACT_CANONICAL, (int)rows, 32, 96);
  if (status) goto cleanup;
  /* 6: window cosine normalization (E4 out). */
  {
    float scale = 0.0f;
    status = nr_sm30_mem_download(ctx, &scale, deviceModel->scale, 4);
    if (status) goto cleanup;
    status = launch1D(ctx, nrsm30::kNormalizeBlock, rows, (uint8_t*)normalized,
                      (const uint16_t*)qkv, scale, rows);
    if (status) goto cleanup;
  }
  /* 7: window attention over the whole field (one 64-thread block per window). */
  {
    int windows = (width / 8) * (height / 8);
    float scale = 0.0f;
    status = nr_sm30_mem_download(ctx, &scale, deviceModel->scale, 4);
    if (status) goto cleanup;
    nrsm30::kWindowAttention<<<dim3((unsigned)windows), dim3(64), 0, ctx->stream>>>(
        (uint8_t*)attended, (const uint8_t*)normalized, (const uint16_t*)deviceModel->prior, scale,
        width, height, 0);
    cudaError_t error = cudaGetLastError();
    if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); status = NR_SM30_ERROR_CUDA; goto cleanup; }
    error = cudaStreamSynchronize(ctx->stream);
    if (error != cudaSuccess) { setLast(ctx, cudaGetErrorString(error)); status = NR_SM30_ERROR_CUDA; goto cleanup; }
  }
  /* 8+9: projection seeded with the attention skip; E4 publication. */
  status = launch1D(ctx, nrsm30::kSeedScaleF16, rows * 32, (float*)seed,
                    (const uint16_t*)ffnResidual, (const uint16_t*)deviceModel->attnSkip, rows * 32);
  if (status) goto cleanup;
  status = launch2D(ctx, nrsm30::kGemmFp8, (int)rows, 32, (uint8_t*)out, (const uint8_t*)attended,
                    (const uint8_t*)deviceModel->projection, (const float*)seed,
                    NR_SM30_CONTRACT_CANONICAL, (int)rows, 32, 32, 0);
  if (status) goto cleanup;

  /* Captures: download the requested intermediates. */
  if (capture) {
    if (capture->projectedFp16) status = nr_sm30_mem_download(ctx, capture->projectedFp16, projectedFp16, rows * 32 * 2);
    if (!status && capture->projected) status = nr_sm30_mem_download(ctx, capture->projected, projected, rows * 32);
    if (!status && capture->ffn) status = nr_sm30_mem_download(ctx, capture->ffn, ffn, rows * 128);
    if (!status && capture->ffnResidual) status = nr_sm30_mem_download(ctx, capture->ffnResidual, ffnResidual, rows * 32 * 2);
    if (!status && capture->ffnQuantized) status = nr_sm30_mem_download(ctx, capture->ffnQuantized, ffnQuantized, rows * 32);
    if (!status && capture->qkv) status = nr_sm30_mem_download(ctx, capture->qkv, qkv, rows * 96 * 2);
    if (!status && capture->normalized) status = nr_sm30_mem_download(ctx, capture->normalized, normalized, rows * 96);
    if (!status && capture->attended) status = nr_sm30_mem_download(ctx, capture->attended, attended, rows * 32);
  }

cleanup:;
  void* buffers[] = {projectedFp16, projected, ffn,        ffnResidual, ffnQuantized,
                     qkv,           normalized, attended,  seed};
  for (void* buffer : buffers)
    if (buffer) nr_sm30_mem_free(ctx, buffer);
  return status;
}
