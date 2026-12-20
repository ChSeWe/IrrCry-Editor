#include "graphics/sort/FrustumCullingInternal.h"
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <emmintrin.h>
#endif
namespace irrcry::graphics::detail {
void cullSpheresSSE2(const float*x,const float*y,const float*z,const float*r,std::size_t n,const FrustumPlane*p,std::size_t planes,std::uint8_t*out) noexcept {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    std::size_t i=0;const __m128 zero=_mm_setzero_ps();
    for(;i+4<=n;i+=4){const __m128 vx=_mm_loadu_ps(x+i),vy=_mm_loadu_ps(y+i),vz=_mm_loadu_ps(z+i),vr=_mm_loadu_ps(r+i);__m128 pass=_mm_castsi128_ps(_mm_set1_epi32(-1));
        for(std::size_t j=0;j<planes;++j){const auto&f=p[j];__m128 d=_mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_set1_ps(f.x),vx),_mm_mul_ps(_mm_set1_ps(f.y),vy)),_mm_add_ps(_mm_mul_ps(_mm_set1_ps(f.z),vz),_mm_set1_ps(f.distance)));const __m128 outside=_mm_cmplt_ps(d,_mm_sub_ps(zero,vr));pass=_mm_andnot_ps(outside,pass);}
        const int mask=_mm_movemask_ps(pass);for(int k=0;k<4;++k)out[i+static_cast<std::size_t>(k)]=static_cast<std::uint8_t>((mask>>k)&1);
    }
    cullSpheresScalar(x+i,y+i,z+i,r+i,n-i,p,planes,out+i);
#else
    cullSpheresScalar(x,y,z,r,n,p,planes,out);
#endif
}
} // namespace irrcry::graphics::detail
