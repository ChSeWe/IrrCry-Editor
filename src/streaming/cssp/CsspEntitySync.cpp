#include "streaming/cssp/CsspEntitySync.h"

#include <algorithm>
#include <cmath>

namespace irrcry::streaming::cssp {
namespace {
bool finite(Vec3 p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
bool traitsEqual(const GameplayTraits& a, const GameplayTraits& b) noexcept {
    return a.player==b.player && a.criticalPhysics==b.criticalPhysics &&
           a.moving==b.moving && a.visible==b.visible && a.strideHint==b.strideHint;
}
// streaming::Vec3 (unlike core::Vec3) has no operator==.
bool positionsEqual(Vec3 a, Vec3 b) noexcept { return a.x==b.x && a.y==b.y && a.z==b.z; }
} // namespace

CsspEntitySync::CsspEntitySync(ChronoStrideScheduler& scheduler) : scheduler_(scheduler) {}

Importance CsspEntitySync::importanceFor(const GameplayTraits& traits) noexcept {
    if (traits.player) return Importance::Player;
    if (traits.criticalPhysics) return Importance::CriticalPhysics;
    if (traits.moving) return Importance::Gameplay;
    return Importance::Ambient;
}

bool CsspEntitySync::registerEntity(const GameplayEntityState& state, Vec3 camera, std::uint64_t frame) {
    if (state.id==0 || !finite(state.position) || !finite(camera)) return false;
    EntityDesc desc;
    desc.id=state.id;
    desc.position=state.position;
    desc.importance=importanceFor(state.traits);
    desc.visible=state.traits.visible;
    desc.moving=state.traits.moving;
    desc.forcedStride=state.traits.strideHint;
    if (!scheduler_.upsert(desc,camera,frame)) return false;
    tracked_[state.id]={state.position,state.traits};
    return true;
}

bool CsspEntitySync::updateEntity(const GameplayEntityState& state, Vec3 camera, std::uint64_t frame) {
    if (state.id==0 || !finite(state.position) || !finite(camera)) return false;
    const auto it=tracked_.find(state.id);
    if (it==tracked_.end()) return registerEntity(state,camera,frame);
    const bool traitsChanged=!traitsEqual(it->second.traits,state.traits);
    const bool moved=!positionsEqual(it->second.position,state.position);
    it->second={state.position,state.traits};
    if (traitsChanged) {
        // Importance/visibility/movement/stride-hint changes require a full
        // re-registration; a plain position update keeps the current schedule.
        EntityDesc desc;
        desc.id=state.id;
        desc.position=state.position;
        desc.importance=importanceFor(state.traits);
        desc.visible=state.traits.visible;
        desc.moving=state.traits.moving;
        desc.forcedStride=state.traits.strideHint;
        return scheduler_.upsert(desc,camera,frame);
    }
    if (moved) return scheduler_.updatePosition(state.id,state.position,camera,frame);
    return scheduler_.refresh(state.id,camera,frame);
}

bool CsspEntitySync::unregisterEntity(std::uint64_t id) {
    if (tracked_.erase(id)==0) return false;
    return scheduler_.remove(id);
}

bool CsspEntitySync::promoteForContact(std::uint64_t id, std::uint64_t frame, std::string reason) {
    if (tracked_.find(id)==tracked_.end()) return false;
    return scheduler_.promote(id,frame,std::move(reason));
}

FrameSyncResult CsspEntitySync::frameSync(std::span<const GameplayEntityState> states, Vec3 camera, std::uint64_t frame) {
    FrameSyncResult result;
    if (!finite(camera)) {
        // A bad camera must not corrupt registrations; report the current due set only.
        scheduler_.collectDue(frame,result.due);
        return result;
    }
    // Last state wins for duplicated ids within one frame snapshot.
    dedupScratch_.assign(states.begin(),states.end());
    std::stable_sort(dedupScratch_.begin(),dedupScratch_.end(),
                     [](const GameplayEntityState& a,const GameplayEntityState& b){return a.id<b.id;});
    for (std::size_t i=0;i<dedupScratch_.size();) {
        std::size_t j=i+1;
        while (j<dedupScratch_.size() && dedupScratch_[j].id==dedupScratch_[i].id) ++j;
        const auto& state=dedupScratch_[j-1];
        if (state.id!=0 && finite(state.position)) {
            const auto it=tracked_.find(state.id);
            if (it==tracked_.end()) {
                if (registerEntity(state,camera,frame)) ++result.registered;
            } else if (!traitsEqual(it->second.traits,state.traits) || !positionsEqual(it->second.position,state.position)) {
                (void)updateEntity(state,camera,frame);
                ++result.updated;
            }
        }
        i=j;
    }
    // Ids that vanished from the ECS snapshot leave the scheduler.
    std::vector<std::uint64_t> presentIds;
    presentIds.reserve(dedupScratch_.size());
    for (const auto& state:dedupScratch_) if (state.id!=0) presentIds.push_back(state.id);
    std::sort(presentIds.begin(),presentIds.end());
    presentIds.erase(std::unique(presentIds.begin(),presentIds.end()),presentIds.end());
    for (auto it=tracked_.begin();it!=tracked_.end();) {
        if (!std::binary_search(presentIds.begin(),presentIds.end(),it->first)) {
            const auto stale=it++;
            (void)scheduler_.remove(stale->first);
            tracked_.erase(stale);
            ++result.removed;
        } else {
            ++it;
        }
    }
    scheduler_.collectDue(frame,result.due);
    return result;
}

} // namespace irrcry::streaming::cssp
