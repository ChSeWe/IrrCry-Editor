#include "render/MultiMeshPool.h"

#include <algorithm>
#include <map>
#include <mutex>

namespace irrcry::render {

MultiMeshPool::MultiMeshPool(std::size_t capacity):m_capacity(std::max<std::size_t>(1,capacity)) {
    m_slots.reserve(m_capacity);
}
bool MultiMeshPool::validUnlocked(MultiMeshHandle h) const noexcept {
    return h.valid() && h.index<m_slots.size() && m_slots[h.index].occupied &&
           m_slots[h.index].generation==h.generation;
}
MultiMeshHandle MultiMeshPool::add(MultiMeshInstance instance) {
    if(instance.meshKey.empty()||instance.materialKey.empty()||instance.hasBlendShapes) return {};
    std::unique_lock lock(m_mutex);
    std::uint32_t index{};
    if(!m_free.empty()){index=m_free.back();m_free.pop_back();}
    else {if(m_slots.size()>=m_capacity)return {};index=static_cast<std::uint32_t>(m_slots.size());m_slots.emplace_back();}
    auto& slot=m_slots[index]; slot.value=std::move(instance);slot.occupied=true;++m_active;
    if(slot.generation==0)slot.generation=1;
    return {index,slot.generation};
}
bool MultiMeshPool::update(MultiMeshHandle handle,const MultiMeshInstance& instance) {
    if(instance.meshKey.empty()||instance.materialKey.empty()||instance.hasBlendShapes)return false;
    std::unique_lock lock(m_mutex);if(!validUnlocked(handle))return false;
    m_slots[handle.index].value=instance;return true;
}
bool MultiMeshPool::remove(MultiMeshHandle handle) {
    std::unique_lock lock(m_mutex);if(!validUnlocked(handle))return false;
    auto& slot=m_slots[handle.index];slot.occupied=false;slot.value={};
    ++slot.generation;if(slot.generation==0)++slot.generation;
    m_free.push_back(handle.index);--m_active;return true;
}
MultiMeshBuildResult MultiMeshPool::buildBatches(std::size_t recommendedLightLimit) const {
    std::shared_lock lock(m_mutex);
    MultiMeshBuildResult result;
    std::map<std::pair<std::string,std::string>,std::vector<MultiMeshInstance>> groups;
    for(const auto& slot:m_slots) {
        if(!slot.occupied||!slot.value.active)continue;
        if(slot.value.hasBlendShapes){++result.ignoredBlendShapeInstances;continue;}
        if(slot.value.isLight){++result.lightInstances;continue;}
        groups[{slot.value.meshKey,slot.value.materialKey}].push_back(slot.value);
    }
    result.batches.reserve(groups.size());
    for(auto& [key,instances]:groups)result.batches.push_back({key.first,key.second,std::move(instances)});
    if(result.lightInstances>recommendedLightLimit)
        result.warnings.push_back("Instanced light count exceeds the configured per-batch light limit; split the batch or reduce light overlap.");
    if(result.ignoredBlendShapeInstances)
        result.warnings.push_back("Blend-shape meshes are excluded from MultiMesh batches and require the skinned/animated path.");
    return result;
}
std::size_t MultiMeshPool::activeCount() const noexcept {std::shared_lock lock(m_mutex);return m_active;}
void MultiMeshPool::clear(){std::unique_lock lock(m_mutex);for(auto&slot:m_slots){slot.occupied=false;slot.value={};++slot.generation;if(slot.generation==0)++slot.generation;}m_free.clear();for(std::uint32_t i=0;i<m_slots.size();++i)m_free.push_back(i);m_active=0;}

} // namespace irrcry::render
