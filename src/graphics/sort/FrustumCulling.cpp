#include "graphics/sort/FrustumCulling.h"
#include "graphics/sort/FrustumCullingInternal.h"
#include "core/CpuFeatures.h"
#include <algorithm>
namespace irrcry::graphics {
CullingBackend activeCullingBackend() noexcept {
    const auto features = core::CpuFeatures::detect();
#if defined(IRRCRY_HAS_AVX_KERNELS)
    if(features.avx)return CullingBackend::AVX;
#endif
    if(features.sse2)return CullingBackend::SSE2;
    return CullingBackend::Scalar;
}
void cullSpheres(std::span<const float>x,std::span<const float>y,std::span<const float>z,std::span<const float>r,std::span<const FrustumPlane>p,std::span<std::uint8_t>v)noexcept{
    const auto n=std::min({x.size(),y.size(),z.size(),r.size(),v.size()});
    if (n == 0) return;
    const auto features = core::CpuFeatures::detect();
#if defined(IRRCRY_HAS_AVX_KERNELS)
    if(features.avx){detail::cullSpheresAVX(x.data(),y.data(),z.data(),r.data(),n,p.data(),p.size(),v.data());return;}
#endif
    if(features.sse2){detail::cullSpheresSSE2(x.data(),y.data(),z.data(),r.data(),n,p.data(),p.size(),v.data());return;}
    detail::cullSpheresScalar(x.data(),y.data(),z.data(),r.data(),n,p.data(),p.size(),v.data());
}
} // namespace irrcry::graphics
