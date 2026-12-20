/* Device kernel declarations for the SM30 backend. The definitions live in
 * kernels_sm30.cu; runtime.cu launches through these declarations. */
#ifndef NR_SM30_KERNELS_DECL_H
#define NR_SM30_KERNELS_DECL_H

#include <cuda_runtime.h>

#include <cstddef>
#include <cstdint>

namespace nrsm30 {

__global__ void kF32ToF16(uint16_t* out, const float* in, size_t n);
__global__ void kF16ToF32(float* out, const uint16_t* in, size_t n);
__global__ void kF32ToE4(uint8_t* out, const float* in, size_t n);
__global__ void kE4ToF32(float* out, const uint8_t* in, size_t n);
__global__ void kSiluF16(uint16_t* out, const uint16_t* in, size_t n);
__global__ void kExpWeightF16(uint16_t* out, const uint16_t* in, size_t n);

__global__ void kGemmFp8(uint8_t* out, const uint8_t* a, const uint8_t* w, const float* initial,
                         int contract, int m, int k, int n, int partition);
__global__ void kGemmFp8F16Out(uint16_t* out, const uint8_t* a, const uint8_t* w, int contract,
                               int m, int k, int n);
__global__ void kSeedScaleF16(float* out, const uint16_t* residual, const uint16_t* scale,
                              size_t n);
__global__ void kF16ToE4(uint8_t* out, const uint16_t* in, size_t n);
__global__ void kGemmF16F32In(uint16_t* out, const float* a, const uint16_t* w, int m, int k, int n);
__global__ void kGemmFp8SiluE4(uint8_t* out, const uint8_t* a, const uint8_t* w, int contract,
                               int m, int k, int n);
__global__ void kGemmFp8DualOut(uint16_t* rawOut, uint8_t* e4Out, const uint8_t* a,
                                const uint8_t* w, const float* initial, int contract, int m, int k,
                                int n);
__global__ void kNormalizeBlock(uint8_t* out, const uint16_t* qkv, float scale, size_t tokens);
__global__ void kGemmF16(uint16_t* out, const uint16_t* a, const uint16_t* w, int m, int k, int n);
__global__ void kGemmF32(float* out, const float* a, const float* w, int m, int k, int n);
__global__ void kPool2x2F16(uint16_t* out, const uint16_t* in, int iw, int ih, int ow, int oh,
                            int channels);
__global__ void kUpsampleMergeF16(uint16_t* out, const uint16_t* projection, const uint16_t* skip,
                                  const uint16_t* scale, size_t n);
__global__ void kWindowAttention(uint8_t* out, const uint8_t* qkv, const uint16_t* prior,
                                 float scale, int width, int height, int head);

}  // namespace nrsm30

#endif /* NR_SM30_KERNELS_DECL_H */
