#include "render/ShadowMesh.h"

#include <bit>
#include <cmath>
#include <unordered_map>

namespace irrcry::render {
namespace {
struct PositionKey {
    std::uint32_t x{},y{},z{};
    friend bool operator==(const PositionKey&,const PositionKey&) = default;
};
struct PositionHash {
    std::size_t operator()(const PositionKey& p) const noexcept {
        std::size_t h=p.x;
        h=(h*16777619u)^p.y;
        h=(h*16777619u)^p.z;
        return h;
    }
};
PositionKey keyOf(const core::Vec3& v) noexcept {
    return {std::bit_cast<std::uint32_t>(v.x),std::bit_cast<std::uint32_t>(v.y),std::bit_cast<std::uint32_t>(v.z)};
}
}

bool buildShadowMesh(std::span<const core::Vec3> vertices,
                     std::span<const std::uint32_t> indices,
                     ShadowMesh& output,std::string* error) {
    if(indices.empty() || indices.size()%3u!=0u) {
        if(error)*error="shadow mesh indices must contain complete triangles";
        return false;
    }
    ShadowMesh candidate;
    std::unordered_map<PositionKey,std::uint32_t,PositionHash> remap;
    remap.reserve(std::min(vertices.size(),indices.size()));
    candidate.indices.reserve(indices.size());
    for(std::size_t triangle=0;triangle<indices.size();triangle+=3u) {
        const auto ia=indices[triangle],ib=indices[triangle+1],ic=indices[triangle+2];
        if(ia>=vertices.size()||ib>=vertices.size()||ic>=vertices.size()) {
            if(error)*error="shadow mesh index references a vertex outside the source buffer";
            return false;
        }
        const auto& a=vertices[ia]; const auto& b=vertices[ib]; const auto& c=vertices[ic];
        if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)||
           !std::isfinite(b.x)||!std::isfinite(b.y)||!std::isfinite(b.z)||
           !std::isfinite(c.x)||!std::isfinite(c.y)||!std::isfinite(c.z)) {
            if(error)*error="shadow mesh contains a non-finite position";
            return false;
        }
        const core::Vec3 ab=b-a,ac=c-a;
        const core::Vec3 normal{ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x};
        if(normal.x*normal.x+normal.y*normal.y+normal.z*normal.z<=1.0e-16f) continue;
        for(const auto sourceIndex:{ia,ib,ic}) {
            const auto& position=vertices[sourceIndex];
            const auto key=keyOf(position);
            auto [it,inserted]=remap.emplace(key,static_cast<std::uint32_t>(candidate.positions.size()));
            if(inserted) candidate.positions.push_back(position);
            candidate.indices.push_back(it->second);
        }
    }
    if(candidate.indices.empty()) {
        if(error)*error="source mesh contains no non-degenerate triangles";
        return false;
    }
    output=std::move(candidate);
    if(error)error->clear();
    return true;
}
} // namespace irrcry::render
