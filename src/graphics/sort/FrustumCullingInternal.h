#pragma once
#include "graphics/sort/FrustumCulling.h"
namespace irrcry::graphics::detail {
void cullSpheresScalar(const float*,const float*,const float*,const float*,std::size_t,const FrustumPlane*,std::size_t,std::uint8_t*) noexcept;
void cullSpheresSSE2(const float*,const float*,const float*,const float*,std::size_t,const FrustumPlane*,std::size_t,std::uint8_t*) noexcept;
#ifdef IRRCRY_HAS_AVX_KERNELS
void cullSpheresAVX(const float*,const float*,const float*,const float*,std::size_t,const FrustumPlane*,std::size_t,std::uint8_t*) noexcept;
#endif
}
