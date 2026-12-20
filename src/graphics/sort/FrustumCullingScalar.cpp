#include "graphics/sort/FrustumCullingInternal.h"
namespace irrcry::graphics::detail {
void cullSpheresScalar(const float*x,const float*y,const float*z,const float*r,std::size_t n,const FrustumPlane*p,std::size_t planes,std::uint8_t*out) noexcept {
    for(std::size_t i=0;i<n;++i){bool inside=true;for(std::size_t j=0;j<planes;++j){const auto&f=p[j];if(f.x*x[i]+f.y*y[i]+f.z*z[i]+f.distance < -r[i]){inside=false;break;}}out[i]=inside?1u:0u;}
}
}
