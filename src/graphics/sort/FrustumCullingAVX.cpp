#include "graphics/sort/FrustumCullingInternal.h"
#include <immintrin.h>
namespace irrcry::graphics::detail {
void cullSpheresAVX(const float*x,const float*y,const float*z,const float*r,std::size_t n,const FrustumPlane*p,std::size_t planes,std::uint8_t*out) noexcept {
    std::size_t i=0;const __m256 zero=_mm256_setzero_ps();
    for(;i+8<=n;i+=8){const __m256 vx=_mm256_loadu_ps(x+i),vy=_mm256_loadu_ps(y+i),vz=_mm256_loadu_ps(z+i),vr=_mm256_loadu_ps(r+i);__m256 pass=_mm256_castsi256_ps(_mm256_set1_epi32(-1));
        for(std::size_t j=0;j<planes;++j){const auto&f=p[j];__m256 d=_mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(_mm256_set1_ps(f.x),vx),_mm256_mul_ps(_mm256_set1_ps(f.y),vy)),_mm256_add_ps(_mm256_mul_ps(_mm256_set1_ps(f.z),vz),_mm256_set1_ps(f.distance)));const __m256 outside=_mm256_cmp_ps(d,_mm256_sub_ps(zero,vr),_CMP_LT_OQ);pass=_mm256_andnot_ps(outside,pass);}
        const int mask=_mm256_movemask_ps(pass);for(int k=0;k<8;++k)out[i+static_cast<std::size_t>(k)]=static_cast<std::uint8_t>((mask>>k)&1);
    }
    cullSpheresSSE2(x+i,y+i,z+i,r+i,n-i,p,planes,out+i);
}
} // namespace irrcry::graphics::detail
