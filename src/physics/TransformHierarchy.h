#pragma once
#include "core/SceneBridge.h"
#include "physics/PhysicsTypes.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <unordered_set>
#include <vector>

namespace irrcry::physics::hierarchy {
struct TRS { core::Vec3 position{}; Quat rotation{}; core::Vec3 scale{1,1,1}; };
inline Quat mul(Quat a, Quat b) noexcept { return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y, a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x, a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w, a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z}; }
inline Quat conjugate(Quat q) noexcept { return {-q.x,-q.y,-q.z,q.w}; }
inline Quat normalize(Quat q) noexcept { float l=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w); if(l<1e-8f)return {}; return {q.x/l,q.y/l,q.z/l,q.w/l}; }
inline core::Vec3 rotate(Quat q, core::Vec3 v) noexcept { Quat p{v.x,v.y,v.z,0}; auto r=mul(mul(normalize(q),p),conjugate(normalize(q))); return {r.x,r.y,r.z}; }
inline core::Vec3 hadamard(core::Vec3 a, core::Vec3 b) noexcept { return {a.x*b.x,a.y*b.y,a.z*b.z}; }
inline core::Vec3 safeDivide(core::Vec3 a, core::Vec3 b) noexcept { auto d=[](float x,float y){return std::abs(y)<1e-7f?0.0f:x/y;}; return {d(a.x,b.x),d(a.y,b.y),d(a.z,b.z)}; }
inline TRS compose(const TRS& p,const TRS& l) noexcept { TRS w; w.scale=hadamard(p.scale,l.scale); w.rotation=normalize(mul(p.rotation,l.rotation)); w.position=p.position+rotate(p.rotation,hadamard(p.scale,l.position)); return w; }
inline TRS toWorld(const core::ISceneBridge& scene, core::EntityId id, bool* cycle=nullptr) {
    std::unordered_set<std::uint64_t> seen; TRS result{}; std::vector<TRS> chain;
    auto current=id;
    while(current.isValid()) {
        if(!seen.insert(current.value).second){if(cycle)*cycle=true;return {};}
        auto p=scene.getEntityPosition(current); auto r=scene.getEntityRotation(current); auto s=scene.getEntityScale(current);
        if(!p) return {};
        chain.push_back({*p, eulerDegToQuat(r.value_or(core::Vec3{})),s.value_or(core::Vec3{1,1,1})});
        auto parent=scene.getEntityParent(current); if(!parent)break; current=*parent;
    }
    for(auto it=chain.rbegin();it!=chain.rend();++it) result=compose(result,*it);
    return result;
}
inline std::optional<TRS> tryToLocal(const TRS& parent, const TRS& world) noexcept {
    constexpr float epsilon = 1e-7f;
    if (std::abs(parent.scale.x) < epsilon || std::abs(parent.scale.y) < epsilon ||
        std::abs(parent.scale.z) < epsilon) return std::nullopt;
    TRS local;
    local.scale = safeDivide(world.scale, parent.scale);
    local.rotation = normalize(mul(conjugate(normalize(parent.rotation)), world.rotation));
    local.position = safeDivide(rotate(conjugate(normalize(parent.rotation)),
                                        world.position - parent.position), parent.scale);
    const auto finite = [](core::Vec3 v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!finite(local.position) || !finite(local.scale) ||
        !std::isfinite(local.rotation.x) || !std::isfinite(local.rotation.y) ||
        !std::isfinite(local.rotation.z) || !std::isfinite(local.rotation.w)) return std::nullopt;
    return local;
}
inline TRS toLocal(const TRS& parent, const TRS& world) noexcept {
    return tryToLocal(parent, world).value_or(TRS{});
}
inline core::Vec3 scaleBox(core::Vec3 half,core::Vec3 scale) noexcept { return {std::abs(half.x*scale.x),std::abs(half.y*scale.y),std::abs(half.z*scale.z)}; }
inline void scaleShape(ShapeDesc& shape,core::Vec3 scale) noexcept {
    const float ax=std::abs(scale.x), ay=std::abs(scale.y), az=std::abs(scale.z);
    if(shape.type==ShapeType::Box) shape.halfExtents=scaleBox(shape.halfExtents,scale);
    else if(shape.type==ShapeType::Sphere) shape.radius*=std::max({ax,ay,az});
    else if(shape.type==ShapeType::Capsule){shape.radius*=std::max(ax,az);shape.halfHeight*=ay;}
}
} // namespace irrcry::physics::hierarchy
