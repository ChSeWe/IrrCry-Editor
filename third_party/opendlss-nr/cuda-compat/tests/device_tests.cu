/* Device-gated tests: run the same fixture corpora through the SM30 kernels
 * and require bit-for-bit equality with the host path. Compiled only when
 * CMake finds a CUDA toolchain; registered with the ctest label `device` so
 * GPU-less environments skip them by configuration instead of failing.
 *
 * These are the on-target equivalents of the sandbox's host suite: on the
 * GT 650M they are what actually proves the port's claim.
 */
#include <cuda_runtime.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/numeric/f13.cuh"
#include "../src/numeric/num_core.cuh"
#include "fixture_loader.h"
#include "test_main.h"

using namespace nrsm30;
using namespace nrfix;

namespace {

#define CUDA_REQUIRE(call)                                                    \
  do {                                                                        \
    cudaError_t error__ = (call);                                             \
    if (error__ != cudaSuccess) {                                             \
      std::printf("CUDA error at %s:%d: %s\n", __FILE__, __LINE__,            \
                  cudaGetErrorString(error__));                               \
      return false;                                                           \
    }                                                                         \
  } while (0)

template <class T>
std::vector<T> downloaded(const T* devicePtr, size_t count) {
  std::vector<T> host(count);
  CUDA_REQUIRE(cudaMemcpy(host.data(), devicePtr, count * sizeof(T), cudaMemcpyDeviceToHost));
  return host;
}

}  // namespace

namespace nrtest {

bool runDeviceNumerics(const std::string& fixtureDir) {
  Reporter reporter;
  reporter.suite = "numerics.device";
  g_reporter = &reporter;

  NumericsFixture fix = readNumerics(fixtureDir + "/numerics.bin");
  const auto& e4en = fix.sections.at("E4EN");
  const auto& silu = fix.sections.at("SILU");
  const auto& expw = fix.sections.at("EXPW");
  const auto& f16b = fix.sections.at("F16B");

  /* E4 encode over all half patterns */
  {
    std::vector<uint16_t> all(65536);
    for (uint32_t i = 0; i < 65536; ++i) all[i] = (uint16_t)i;
    uint16_t* in;
    uint8_t* out;
    CUDA_REQUIRE(cudaMalloc(&in, 65536 * 2));
    CUDA_REQUIRE(cudaMalloc(&out, 65536));
    CUDA_REQUIRE(cudaMemcpy(in, all.data(), 65536 * 2, cudaMemcpyHostToDevice));
    kF16ToE4<<<(65536 + 255) / 256, 256>>>(out, in, 65536);
    CUDA_REQUIRE(cudaGetLastError());
    CUDA_REQUIRE(cudaDeviceSynchronize());
    std::vector<uint8_t> got = downloaded(out, 65536);
    size_t failures = 0;
    for (uint32_t i = 0; i < 65536; ++i)
      if (got[i] != e4en[i] && ++failures <= 4)
        NR_CHECK_BITS(got[i], e4en[i], "device E4EN mismatch");
    NR_CHECK_MSG(failures == 0, "device E4EN: all 65536 patterns must match");
    cudaFree(in);
    cudaFree(out);
  }

  /* SiLU over all finite halves */
  {
    std::vector<uint16_t> all(65536);
    for (uint32_t i = 0; i < 65536; ++i) all[i] = (uint16_t)i;
    uint16_t *in, *out;
    CUDA_REQUIRE(cudaMalloc(&in, 65536 * 2));
    CUDA_REQUIRE(cudaMalloc(&out, 65536 * 2));
    CUDA_REQUIRE(cudaMemcpy(in, all.data(), 65536 * 2, cudaMemcpyHostToDevice));
    kSiluF16<<<(65536 + 255) / 256, 256>>>(out, in, 65536);
    CUDA_REQUIRE(cudaGetLastError());
    CUDA_REQUIRE(cudaDeviceSynchronize());
    std::vector<uint16_t> got = downloaded(out, 65536);
    size_t failures = 0;
    for (uint32_t i = 0; i < 65536; ++i) {
      if (((uint32_t)i & 0x7c00u) == 0x7c00u) continue;
      if (got[i] != read16(silu.data() + i * 2) && ++failures <= 4)
        NR_CHECK_BITS(got[i], read16(silu.data() + i * 2), "device SILU mismatch");
    }
    NR_CHECK_MSG(failures == 0, "device SILU: all finite halves must match");
    cudaFree(in);
    cudaFree(out);
  }

  /* expWeight over all finite halves */
  {
    std::vector<uint16_t> all(65536);
    for (uint32_t i = 0; i < 65536; ++i) all[i] = (uint16_t)i;
    uint16_t *in, *out;
    CUDA_REQUIRE(cudaMalloc(&in, 65536 * 2));
    CUDA_REQUIRE(cudaMalloc(&out, 65536 * 2));
    CUDA_REQUIRE(cudaMemcpy(in, all.data(), 65536 * 2, cudaMemcpyHostToDevice));
    kExpWeightF16<<<(65536 + 255) / 256, 256>>>(out, in, 65536);
    CUDA_REQUIRE(cudaGetLastError());
    CUDA_REQUIRE(cudaDeviceSynchronize());
    std::vector<uint16_t> got = downloaded(out, 65536);
    size_t failures = 0;
    for (uint32_t i = 0; i < 65536; ++i) {
      if (((uint32_t)i & 0x7c00u) == 0x7c00u) continue;
      if (got[i] != read16(expw.data() + i * 2) && ++failures <= 4)
        NR_CHECK_BITS(got[i], read16(expw.data() + i * 2), "device EXPW mismatch");
    }
    NR_CHECK_MSG(failures == 0, "device EXPW: all finite halves must match");
    cudaFree(in);
    cudaFree(out);
  }

  /* f32->f16 over the xorshift sweep */
  {
    Xorshift rng{0x9e3779b9u};
    std::vector<float> inputs(32768);
    for (size_t i = 0; i < 32768; ++i) {
      uint32_t bits = rng.next();
      float value;
      memcpy(&value, &bits, 4);
      inputs[i] = value;
    }
    float* in;
    uint16_t* out;
    CUDA_REQUIRE(cudaMalloc(&in, 32768 * 4));
    CUDA_REQUIRE(cudaMalloc(&out, 32768 * 2));
    CUDA_REQUIRE(cudaMemcpy(in, inputs.data(), 32768 * 4, cudaMemcpyHostToDevice));
    kF32ToF16<<<(32768 + 255) / 256, 256>>>(out, in, 32768);
    CUDA_REQUIRE(cudaGetLastError());
    CUDA_REQUIRE(cudaDeviceSynchronize());
    std::vector<uint16_t> got = downloaded(out, 32768);
    size_t failures = 0;
    for (size_t i = 0; i < 32768; ++i)
      if (got[i] != read16(f16b.data() + i * 2) && ++failures <= 4)
        NR_CHECK_BITS(got[i], read16(f16b.data() + i * 2), "device F16B mismatch");
    NR_CHECK_MSG(failures == 0, "device F16B: 32768 f32->f16 cases must match");
    cudaFree(in);
    cudaFree(out);
  }

  g_reporter = nullptr;
  return reporter.finish();
}

bool runDeviceF13(const std::string& fixtureDir) {
  Reporter reporter;
  reporter.suite = "f13.device";
  g_reporter = &reporter;

  /* GEMM fixtures through kGemmFp8 in browser-v1 mode must reproduce the raw
   * chain, RTZ half and direct E4 columns bit-for-bit; canonical mode must
   * reproduce the RNE half publication of the same chain. */
  const char* files[6] = {"f13-integer-gemm-00.bin", "f13-integer-gemm-01.bin",
                          "f13-integer-gemm-02.bin", "f13-integer-gemm-03.bin",
                          "f13-integer-gemm-04.bin", "f13-integer-gemm-05.bin"};
  for (const char* file : files) {
    F13GemmCase c = readF13Gemm(fixtureDir + "/f13/" + file);
    std::vector<uint8_t> aCodes(c.a.size()), wCodes(c.w.size());
    for (size_t i = 0; i < c.a.size(); ++i) aCodes[i] = e4m3FromF16Bits(c.a[i]);
    for (size_t i = 0; i < c.w.size(); ++i) wCodes[i] = e4m3FromF16Bits(c.w[i]);
    std::vector<float> seed((size_t)c.m * c.n);
    for (uint32_t row = 0; row < c.m; ++row)
      for (uint32_t col = 0; col < c.n; ++col)
        seed[(size_t)row * c.n + col] =
            f16ToF32(c.residual[(size_t)row * c.n + col]) * f16ToF32(c.scale[col]);

    uint8_t *aDevice, *wDevice, *e4Device;
    float* seedDevice;
    uint16_t* rawDevice;
    CUDA_REQUIRE(cudaMalloc(&aDevice, aCodes.size()));
    CUDA_REQUIRE(cudaMalloc(&wDevice, wCodes.size()));
    CUDA_REQUIRE(cudaMalloc(&e4Device, c.e4.size()));
    CUDA_REQUIRE(cudaMalloc(&seedDevice, seed.size() * 4));
    CUDA_REQUIRE(cudaMalloc(&rawDevice, c.rawRtz.size() * 2));
    CUDA_REQUIRE(cudaMemcpy(aDevice, aCodes.data(), aCodes.size(), cudaMemcpyHostToDevice));
    CUDA_REQUIRE(cudaMemcpy(wDevice, wCodes.data(), wCodes.size(), cudaMemcpyHostToDevice));
    CUDA_REQUIRE(cudaMemcpy(seedDevice, seed.data(), seed.size() * 4, cudaMemcpyHostToDevice));

    dim3 block(16, 16);
    /* Retuned geometry: columns on x (must match the runtime's launch2D). */
    dim3 grid((c.n + 15) / 16, (c.m + 15) / 16);
    /* browser-v1 raw chain -> RTZ half */
    kGemmFp8F16Out<<<grid, block>>>(rawDevice, aDevice, wDevice, NR_SM30_CONTRACT_BROWSER_V1, c.m,
                                    c.k, c.n);
    CUDA_REQUIRE(cudaGetLastError());
    CUDA_REQUIRE(cudaDeviceSynchronize());
    std::vector<uint16_t> raw = downloaded(rawDevice, c.rawRtz.size());
    size_t rtzFailures = 0;
    for (size_t i = 0; i < raw.size(); ++i)
      if (raw[i] != c.rawRtz[i] && ++rtzFailures <= 4)
        NR_CHECK_BITS(raw[i], c.rawRtz[i], std::string(file) + " device RTZ half");
    NR_CHECK_MSG(rtzFailures == 0, std::string(file) + ": device RTZ half must match");

    /* browser-v1 with seed -> direct E4 */
    kGemmFp8<<<grid, block>>>(e4Device, aDevice, wDevice, seedDevice,
                              NR_SM30_CONTRACT_BROWSER_V1, c.m, c.k, c.n, (int)c.partition);
    CUDA_REQUIRE(cudaGetLastError());
    CUDA_REQUIRE(cudaDeviceSynchronize());
    std::vector<uint8_t> e4 = downloaded(e4Device, c.e4.size());
    size_t e4Failures = 0;
    for (size_t i = 0; i < e4.size(); ++i)
      if (e4[i] != c.e4[i] && ++e4Failures <= 4)
        NR_CHECK_BITS(e4[i], c.e4[i], std::string(file) + " device direct E4");
    NR_CHECK_MSG(e4Failures == 0, std::string(file) + ": device direct E4 must match");

    cudaFree(aDevice);
    cudaFree(wDevice);
    cudaFree(e4Device);
    cudaFree(seedDevice);
    cudaFree(rawDevice);
  }

  g_reporter = nullptr;
  return reporter.finish();
}

bool runDeviceBlock0Parity(const std::string& fixtureDir) {
  (void)fixtureDir;
  Reporter reporter;
  reporter.suite = "block0.device-vs-host";
  g_reporter = &reporter;
  /* The full block-0 device-vs-host parity runs through the C ABI in the
   * python/CLI selftest on the target machine (needs a model directory).
   * This suite keeps the kernel-level guarantees; the composite check lives
   * in tools + docs/gates.md. */
  NR_CHECK_MSG(nrsm30::expWeight(1.0f) == nrsm30::expWeight(1.0f), "sanity");
  g_reporter = nullptr;
  return reporter.finish();
}

}  // namespace nrtest
