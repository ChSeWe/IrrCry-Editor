#include "streaming/cssp/ChronoStrideScheduler.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace irrcry::streaming::cssp {
namespace {
bool finite(Vec3 p) noexcept { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
std::int32_t bucket(float value, float size) noexcept {
    const double v = std::floor(static_cast<double>(value) / static_cast<double>(size));
    if (v < static_cast<double>(std::numeric_limits<std::int32_t>::min())) return std::numeric_limits<std::int32_t>::min();
    if (v > static_cast<double>(std::numeric_limits<std::int32_t>::max())) return std::numeric_limits<std::int32_t>::max();
    return static_cast<std::int32_t>(v);
}
std::size_t mix(std::size_t h, std::size_t v) noexcept {
    return h ^ (v + static_cast<std::size_t>(0x9e3779b97f4a7c15ull) + (h << 6u) + (h >> 2u));
}
unsigned strideIndex(std::uint8_t stride) noexcept {
    switch (stride) { case 1: return 0; case 2: return 1; case 4: return 2; default: return 3; }
}
float distance(Vec3 a, Vec3 b) noexcept {
    const float x=a.x-b.x, y=a.y-b.y, z=a.z-b.z;
    return std::sqrt(x*x+y*y+z*z);
}
}

std::size_t SectorCoordHash::operator()(const SectorCoord& c) const noexcept {
    std::size_t h=std::hash<std::int32_t>{}(c.x); h=mix(h,std::hash<std::int32_t>{}(c.y));
    return mix(h,std::hash<std::int32_t>{}(c.z));
}

ChronoStrideScheduler::ChronoStrideScheduler(Config config) : config_(config) {
    if (!std::isfinite(config_.sectorSize) || config_.sectorSize <= 0.0f) config_.sectorSize=64.0f;
    if (!std::isfinite(config_.verticalBucketSize) || config_.verticalBucketSize <= 0.0f) config_.verticalBucketSize=64.0f;
    if (!std::isfinite(config_.nearDistance) || config_.nearDistance < 0.0f) config_.nearDistance=64.0f;
    if (!std::isfinite(config_.mediumDistance) || config_.mediumDistance < config_.nearDistance) config_.mediumDistance=192.0f;
    if (!std::isfinite(config_.farDistance) || config_.farDistance < config_.mediumDistance) config_.farDistance=512.0f;
}

SectorCoord ChronoStrideScheduler::sectorFor(Vec3 p) const noexcept {
    return {bucket(p.x,config_.sectorSize),bucket(p.y,config_.verticalBucketSize),bucket(p.z,config_.sectorSize)};
}

std::uint8_t ChronoStrideScheduler::chooseStride(const EntityDesc& e, Vec3 camera) const noexcept {
    if (e.importance==Importance::Player || e.importance==Importance::CriticalPhysics || e.moving) return 1;
    // Rev. 11 stride hints (e.g. from .elevel/.elbin ScriptComponents) override the
    // distance classification; the player/critical/moving rule above still wins.
    if (e.forcedStride==1||e.forcedStride==2||e.forcedStride==4||e.forcedStride==8) return e.forcedStride;
    const float d=distance(e.position,camera);
    if (!std::isfinite(d)) return 8;
    if (d<=config_.nearDistance && e.visible) return 1;
    if (d<=config_.mediumDistance && e.visible) return 2;
    if (d<=config_.farDistance) return 4;
    return 8;
}

std::uint8_t ChronoStrideScheduler::chooseSlot(std::uint64_t id, SectorCoord sector, std::uint8_t stride) const noexcept {
    std::size_t h=std::hash<std::uint64_t>{}(id);
    h=mix(h,SectorCoordHash{}(sector));
    return static_cast<std::uint8_t>(h % stride);
}

void ChronoStrideScheduler::indexSector(std::uint64_t id, SectorCoord sector) { sectors_[sector].insert(id); }
void ChronoStrideScheduler::unindexSector(std::uint64_t id, SectorCoord sector) {
    auto it=sectors_.find(sector); if(it==sectors_.end()) return;
    it->second.erase(id); if(it->second.empty()) sectors_.erase(it);
}

void ChronoStrideScheduler::reschedule(State& state, Vec3 camera, std::uint64_t /*frame*/) {
    const auto stride=chooseStride(state.desc,camera);
    const auto sector=sectorFor(state.desc.position);
    const auto slot=chooseSlot(state.desc.id,sector,stride);
    const bool scheduleChanged=state.schedule.id==0 || state.schedule.stride!=stride || state.schedule.slot!=slot;
    state.schedule={state.desc.id,sector,stride,slot};
    if(scheduleChanged) ring_[strideIndex(stride)][slot].push_back(state.desc.id);
}

bool ChronoStrideScheduler::upsert(const EntityDesc& entity, Vec3 camera, std::uint64_t frame) {
    if (entity.id==0 || !finite(entity.position) || !finite(camera)) return false;
    auto [it,inserted]=entities_.try_emplace(entity.id);
    auto& state=it->second;
    if (!inserted && !(state.schedule.sector==sectorFor(entity.position))) unindexSector(entity.id,state.schedule.sector);
    state.desc=entity;
    if (inserted || !(state.schedule.sector==sectorFor(entity.position))) indexSector(entity.id,sectorFor(entity.position));
    const auto oldStride=state.schedule.stride;
    const auto oldSlot=state.schedule.slot;
    const auto oldSector=state.schedule.sector;
    reschedule(state,camera,frame);
    return inserted || oldStride!=state.schedule.stride || oldSlot!=state.schedule.slot || !(oldSector==state.schedule.sector);
}

bool ChronoStrideScheduler::remove(std::uint64_t id) {
    auto it=entities_.find(id); if(it==entities_.end()) return false;
    unindexSector(id,it->second.schedule.sector); entities_.erase(it); promotedThisFrame_.erase(id); return true;
}

bool ChronoStrideScheduler::refresh(std::uint64_t id, Vec3 camera, std::uint64_t frame) {
    auto it=entities_.find(id); if(it==entities_.end()||!finite(camera)) return false;
    reschedule(it->second,camera,frame); return true;
}

bool ChronoStrideScheduler::updatePosition(std::uint64_t id, Vec3 position, Vec3 camera, std::uint64_t frame) {
    auto it=entities_.find(id); if(it==entities_.end()||!finite(position)||!finite(camera)) return false;
    const auto old=it->second.schedule.sector; const auto next=sectorFor(position);
    if(!(old==next)){unindexSector(id,old);indexSector(id,next);}
    it->second.desc.position=position; reschedule(it->second,camera,frame); return true;
}

bool ChronoStrideScheduler::promote(std::uint64_t id, std::uint64_t frame, std::string reason) {
    auto it=entities_.find(id); if(it==entities_.end()) return false;
    auto& schedule=it->second.schedule;
    if(schedule.stride==1) return false;
    schedule.stride=1; schedule.slot=0;
    ring_[0][0].push_back(id);
    promotedThisFrame_.insert(id);
    promotions_.push_back({id,frame,std::move(reason)});
    return true;
}

void ChronoStrideScheduler::collectDue(std::uint64_t frame, std::vector<std::uint64_t>& out) {
    out.clear();
    for (const std::uint8_t stride : {std::uint8_t{1},std::uint8_t{2},std::uint8_t{4},std::uint8_t{8}}) {
        const unsigned si=strideIndex(stride); const unsigned phase=static_cast<unsigned>(frame % stride);
        auto& bucketList=ring_[si][phase];
        for (const auto id : bucketList) {
            const auto it=entities_.find(id); if(it==entities_.end()) continue;
            const auto& sched=it->second.schedule;
            if(sched.stride==stride && sched.slot==phase) out.push_back(id);
        }
        // Rebuild this ring bucket after traversal to bound tombstone accumulation.
        bucketList.erase(std::remove_if(bucketList.begin(),bucketList.end(),[&](std::uint64_t id){
            const auto it=entities_.find(id); return it==entities_.end() || it->second.schedule.stride!=stride || it->second.schedule.slot!=phase;
        }),bucketList.end());
    }
    std::sort(out.begin(),out.end());
    out.erase(std::unique(out.begin(),out.end()),out.end());
    promotedThisFrame_.clear();
}

std::vector<std::uint64_t> ChronoStrideScheduler::collectDue(std::uint64_t frame) { std::vector<std::uint64_t> out; collectDue(frame,out); return out; }
const EntitySchedule* ChronoStrideScheduler::find(std::uint64_t id) const noexcept { auto it=entities_.find(id); return it==entities_.end()?nullptr:&it->second.schedule; }
std::vector<PromotionEvent> ChronoStrideScheduler::consumePromotions(){auto r=std::move(promotions_);promotions_.clear();return r;}
Stats ChronoStrideScheduler::stats() const noexcept {
    Stats s; s.entities=entities_.size(); s.sectors=sectors_.size(); s.promotions=promotions_.size();
    for(const auto& [id,state]:entities_){(void)id;++s.strideCounts[strideIndex(state.schedule.stride)];}
    return s;
}
void ChronoStrideScheduler::clear() noexcept {entities_.clear();sectors_.clear();for(auto& a:ring_)for(auto& b:a)b.clear();promotedThisFrame_.clear();promotions_.clear();}

} // namespace irrcry::streaming::cssp
