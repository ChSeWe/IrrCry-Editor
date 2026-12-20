#include "core/EntityManager.h"

#include <algorithm>
#include <limits>

namespace irrcry::core {

namespace { constexpr std::size_t MaxEntitySlots = 1u << 20u; }

std::uint32_t EntityManager::indexOf(EntityId id) noexcept { return static_cast<std::uint32_t>((id.value & 0xFFFFFFFFull) - 1ull); }
std::uint32_t EntityManager::generationOf(EntityId id) noexcept { return static_cast<std::uint32_t>(id.value >> 32u); }

EntityId EntityManager::create() {
    std::uint32_t index{};
    if (!m_free.empty()) { index=m_free.back();m_free.pop_back(); }
    else {
        if (m_slots.size() >= MaxEntitySlots) return {};
        index=static_cast<std::uint32_t>(m_slots.size());m_slots.emplace_back();
    }
    auto& slot=m_slots[index];slot.alive=true;if(slot.generation==0u)slot.generation=1u;
    ++m_aliveCount;
    return EntityId{(static_cast<std::uint64_t>(slot.generation)<<32u)|(static_cast<std::uint64_t>(index)+1ull)};
}

bool EntityManager::adopt(EntityId entity) {
    if (!entity.isValid() || isAlive(entity)) return false;
    const auto encodedIndex = static_cast<std::uint32_t>(entity.value & 0xFFFFFFFFull);
    if (encodedIndex == 0u) return false;
    const auto index = encodedIndex - 1u;
    if (static_cast<std::size_t>(index) >= MaxEntitySlots) return false;
    if (index >= m_slots.size()) m_slots.resize(static_cast<std::size_t>(index) + 1u);
    auto& slot = m_slots[index];
    if (slot.alive) return false;
    // Remove this slot from the free list if it was previously released.
    std::erase(m_free, index);
    slot.generation = generationOf(entity);
    slot.alive = true;
    ++m_aliveCount;
    return true;
}

bool EntityManager::destroy(EntityId entity) {
    if(!isAlive(entity))return false;
    const auto index=indexOf(entity);auto& slot=m_slots[index];slot.alive=false;
    ++slot.generation;if(slot.generation==0u)++slot.generation;
    m_free.push_back(index);--m_aliveCount;return true;
}

bool EntityManager::isAlive(EntityId entity) const noexcept {
    if(!entity.isValid())return false;
    const auto encodedIndex=static_cast<std::uint32_t>(entity.value&0xFFFFFFFFull);
    if(encodedIndex==0u)return false;
    const auto index=encodedIndex-1u;
    return index<m_slots.size()&&m_slots[index].alive&&m_slots[index].generation==generationOf(entity);
}

void EntityManager::clear() {
    m_free.clear();m_aliveCount=0;
    for(std::uint32_t i=0;i<m_slots.size();++i){auto& slot=m_slots[i];slot.alive=false;++slot.generation;if(slot.generation==0u)++slot.generation;m_free.push_back(i);}
}

} // namespace irrcry::core
