#pragma once

#include "core/Types.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::core {

enum class ComponentKind : std::uint8_t {
    RigidBody = 0,
    TriggerVolume,
    AudioSource,
    AIBehavior,
    ClothWind,
    PrefabInstance
};

[[nodiscard]] inline std::string toString(ComponentKind kind) {
    switch (kind) {
        case ComponentKind::RigidBody:     return "RigidBody";
        case ComponentKind::TriggerVolume: return "TriggerVolume";
        case ComponentKind::AudioSource:   return "AudioSource";
        case ComponentKind::AIBehavior:    return "AIBehavior";
        case ComponentKind::ClothWind:     return "ClothWind";
        case ComponentKind::PrefabInstance:return "PrefabInstance";
    }
    return "Unknown";
}

/**
 * @brief Qt-free CRYENGINE IEntityComponent equivalent attached to logical EntityIds.
 */
struct IEntityComponent {
    virtual ~IEntityComponent() = default;
    [[nodiscard]] virtual ComponentKind kind() const noexcept = 0;
    [[nodiscard]] virtual std::string displayName() const = 0;

    EntityId ownerEntityId;
    bool enabled{true};
};

struct RigidBodyComponent final : public IEntityComponent {
    [[nodiscard]] ComponentKind kind() const noexcept override { return ComponentKind::RigidBody; }
    [[nodiscard]] std::string displayName() const override { return "RigidBody (Jolt 3D / CryPhysics)"; }

    int motionType{2}; // 0=Static, 1=Kinematic, 2=Dynamic
    int shapeType{0};  // 0=Box, 1=Sphere, 2=Capsule
    float mass{10.0f};
    bool isStatic{false};
    bool useGravity{true};
    float gravityScale{1.0f};
    float friction{0.5f};
    float restitution{0.25f};
    float linearDamping{0.05f};
    bool ccdEnabled{false};
    bool grounded{false};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    Vec3 halfExtents{1.0f, 1.0f, 1.0f};
    float radius{0.5f};
    float halfHeight{0.5f};
};

struct TriggerVolumeComponent final : public IEntityComponent {
    [[nodiscard]] ComponentKind kind() const noexcept override { return ComponentKind::TriggerVolume; }
    [[nodiscard]] std::string displayName() const override { return "TriggerVolume"; }

    Vec3 halfExtents{2.0f, 2.0f, 2.0f};
    std::string eventName{"OnTrigger"};
};

struct AudioSourceComponent final : public IEntityComponent {
    [[nodiscard]] ComponentKind kind() const noexcept override { return ComponentKind::AudioSource; }
    [[nodiscard]] std::string displayName() const override { return "AudioSource (ACE)"; }

    std::string audioTrigger{"Play_Ambient"};
    float volume{0.85f};
    float maxDistance{35.0f};
    bool occlusionEnabled{true};
    bool loop{false};
};

struct AIBehaviorComponent final : public IEntityComponent {
    [[nodiscard]] ComponentKind kind() const noexcept override { return ComponentKind::AIBehavior; }
    [[nodiscard]] std::string displayName() const override { return "AIBehavior (MNM/BT)"; }

    std::string behaviorTreeName{"PatrolAndSeek"};
    // Authoring tree + initial blackboard are embedded so .elevel saves retain the link.
    std::string behaviorTreeJson;
    std::string behaviorBlackboardJson;
    float moveSpeed{3.5f};
    float sightRange{16.0f};
    Vec3 patrolTarget{6.0f, 1.0f, 6.0f};
};

struct ClothWindComponent final : public IEntityComponent {
    [[nodiscard]] ComponentKind kind() const noexcept override { return ComponentKind::ClothWind; }
    [[nodiscard]] std::string displayName() const override { return "ClothWind (vCloth)"; }

    float windSensitivity{1.0f};
    float damping{0.4f};
};

struct PrefabInstanceComponent final : public IEntityComponent {
    [[nodiscard]] ComponentKind kind() const noexcept override { return ComponentKind::PrefabInstance; }
    [[nodiscard]] std::string displayName() const override { return "Prefab Instance Link"; }

    std::string prefabGuid;
    std::string instanceGuid;
    std::string localNodeId;
    std::string parentNodeId;
    EntityId parentEntity;
};

/**
 * @brief Registry storing entity components keyed strictly by EntityId.
 */
class ComponentRegistry final {
public:
    template <typename T>
    T* addComponent(EntityId entityId) {
        if (!entityId.isValid()) return nullptr;
        auto& list = m_entityComponents[entityId];
        for (auto& comp : list) {
            if (auto* casted = dynamic_cast<T*>(comp.get())) {
                return casted;
            }
        }
        auto comp = std::make_shared<T>();
        comp->ownerEntityId = entityId;
        T* raw = comp.get();
        list.push_back(std::move(comp));
        return raw;
    }

    std::shared_ptr<IEntityComponent> addComponentByKind(EntityId entityId, ComponentKind kind);
    bool removeComponent(EntityId entityId, ComponentKind kind);
    void removeAllForEntity(EntityId entityId);
    void clear();

    [[nodiscard]] std::vector<std::shared_ptr<IEntityComponent>> componentsForEntity(EntityId entityId) const;
    [[nodiscard]] std::vector<EntityId> entitiesWithComponent(ComponentKind kind) const;

    template <typename T>
    [[nodiscard]] T* findComponent(EntityId entityId) const {
        auto it = m_entityComponents.find(entityId);
        if (it == m_entityComponents.end()) return nullptr;
        for (const auto& comp : it->second) {
            if (auto* casted = dynamic_cast<T*>(comp.get())) {
                return casted;
            }
        }
        return nullptr;
    }

private:
    std::unordered_map<EntityId, std::vector<std::shared_ptr<IEntityComponent>>> m_entityComponents;
};

} // namespace irrcry::core
