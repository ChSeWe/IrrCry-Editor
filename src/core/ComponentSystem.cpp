#include "core/ComponentSystem.h"

#include <algorithm>

namespace irrcry::core {

std::shared_ptr<IEntityComponent> ComponentRegistry::addComponentByKind(EntityId entityId, ComponentKind kind) {
    if (!entityId.isValid()) return nullptr;

    auto& list = m_entityComponents[entityId];
    for (const auto& existing : list) {
        if (existing && existing->kind() == kind) {
            return existing;
        }
    }

    std::shared_ptr<IEntityComponent> comp;
    switch (kind) {
        case ComponentKind::RigidBody:     comp = std::make_shared<RigidBodyComponent>(); break;
        case ComponentKind::TriggerVolume: comp = std::make_shared<TriggerVolumeComponent>(); break;
        case ComponentKind::AudioSource:   comp = std::make_shared<AudioSourceComponent>(); break;
        case ComponentKind::AIBehavior:    comp = std::make_shared<AIBehaviorComponent>(); break;
        case ComponentKind::ClothWind:     comp = std::make_shared<ClothWindComponent>(); break;
        case ComponentKind::PrefabInstance:comp = std::make_shared<PrefabInstanceComponent>(); break;
    }
    if (comp) {
        comp->ownerEntityId = entityId;
        list.push_back(comp);
    }
    return comp;
}

bool ComponentRegistry::removeComponent(EntityId entityId, ComponentKind kind) {
    auto it = m_entityComponents.find(entityId);
    if (it == m_entityComponents.end()) return false;
    const auto erased = std::erase_if(it->second, [kind](const auto& c) {
        return c && c->kind() == kind;
    });
    return erased > 0;
}

void ComponentRegistry::removeAllForEntity(EntityId entityId) {
    m_entityComponents.erase(entityId);
}

void ComponentRegistry::clear() {
    m_entityComponents.clear();
}

std::vector<std::shared_ptr<IEntityComponent>> ComponentRegistry::componentsForEntity(EntityId entityId) const {
    auto it = m_entityComponents.find(entityId);
    if (it == m_entityComponents.end()) return {};
    return it->second;
}

std::vector<EntityId> ComponentRegistry::entitiesWithComponent(ComponentKind kind) const {
    std::vector<EntityId> result;
    for (const auto& [entId, list] : m_entityComponents) {
        for (const auto& comp : list) {
            if (comp && comp->enabled && comp->kind() == kind) {
                result.push_back(entId);
                break;
            }
        }
    }
    return result;
}

} // namespace irrcry::core
