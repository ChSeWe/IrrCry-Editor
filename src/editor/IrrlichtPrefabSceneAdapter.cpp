#include "editor/IrrlichtPrefabSceneAdapter.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <system_error>
#include <unordered_map>

namespace irrcry::editor {
namespace {
using core::json::Value;
std::atomic<std::uint64_t> g_instanceSequence{1};

const prefab::ComponentData* findComponent(const prefab::PrefabNode& node, std::string_view type) {
    const auto it = std::find_if(node.components.begin(), node.components.end(),
        [&](const prefab::ComponentData& c) { return c.type == type; });
    return it == node.components.end() ? nullptr : &*it;
}
const Value* property(const prefab::ComponentData* component, std::string_view key) {
    if (!component) return nullptr;
    const auto it = component->properties.find(key);
    return it == component->properties.end() ? nullptr : &it->second;
}
std::string stringProperty(const prefab::ComponentData* component, std::string_view key,
                           std::string fallback = {}) {
    const auto* v = property(component, key);
    return v && v->isString() ? v->string() : std::move(fallback);
}
double numberProperty(const prefab::ComponentData* component, std::string_view key, double fallback) {
    const auto* v = property(component, key);
    return v && v->isNumber() ? v->number() : fallback;
}
bool boolProperty(const prefab::ComponentData* component, std::string_view key, bool fallback) {
    const auto* v = property(component, key);
    return v && v->isBool() ? v->boolean() : fallback;
}
core::Vec3 vectorProperty(const prefab::ComponentData* component, std::string_view key,
                          core::Vec3 fallback) {
    const auto* v = property(component, key);
    if (!v || !v->isObject()) return fallback;
    const auto read = [&](std::string_view axis, float old) {
        const auto* field = v->get(axis);
        return field && field->isNumber() ? static_cast<float>(field->number()) : old;
    };
    return {read("x", fallback.x), read("y", fallback.y), read("z", fallback.z)};
}
engine::EntityKind parseEntityKind(std::string_view value) {
    if (value == "Cube") return engine::EntityKind::Cube;
    if (value == "Sphere") return engine::EntityKind::Sphere;
    if (value == "PointLight") return engine::EntityKind::PointLight;
    if (value == "Cylinder") return engine::EntityKind::Cylinder;
    if (value == "Plane") return engine::EntityKind::Plane;
    if (value == "WaterVolume") return engine::EntityKind::WaterVolume;
    if (value == "ParticleEmitter") return engine::EntityKind::ParticleEmitter;
    if (value == "Decal") return engine::EntityKind::Decal;
    if (value == "MeshAsset") return engine::EntityKind::MeshAsset;
    return engine::EntityKind::Empty;
}

class SceneSink final : public prefab::InstantiationSink {
public:
    explicit SceneSink(engine::IrrlichtSceneService& scene, core::Vec3 worldOffset,
                       std::vector<core::EntityId>* committedIds)
        : scene_(scene), worldOffset_(worldOffset), committedIds_(committedIds) {}

    bool beginPrefab(const prefab::ResolvedPrefab& resolved, std::string*) override {
        rootGuid_ = resolved.guid;
        instanceGuid_ = rootGuid_ + "#" + std::to_string(g_instanceSequence.fetch_add(1, std::memory_order_relaxed));
        created_.clear(); ids_.clear();
        return true;
    }

    bool createNode(const prefab::PrefabNode& node, std::string* error) override {
        const auto* entity = findComponent(node, "IrrCry.Entity");
        const auto* transformComponent = findComponent(node, "IrrCry.Transform");
        const std::string name = stringProperty(entity, "name", node.name.empty() ? node.localId : node.name);
        const auto kind = parseEntityKind(stringProperty(entity, "kind", "Empty"));
        const std::string assetPath = stringProperty(entity, "assetPath", {});
        const bool visible = boolProperty(entity, "visible", true);

        core::Transform transform;
        transform.position = vectorProperty(transformComponent, "position", transform.position);
        transform.position.x += worldOffset_.x;
        transform.position.y += worldOffset_.y;
        transform.position.z += worldOffset_.z;
        transform.rotationEulerDeg = vectorProperty(transformComponent, "rotationEulerDeg", transform.rotationEulerDeg);
        transform.scale = vectorProperty(transformComponent, "scale", transform.scale);
        if (!finite(transform.position) || !finite(transform.rotationEulerDeg) || !finite(transform.scale)) {
            if (error) *error = "Prefab transform contains non-finite values: " + node.localId;
            return false;
        }

        core::EntityId parentId{};
        if (!node.parentLocalId.empty()) {
            const auto parent = ids_.find(node.parentLocalId);
            if (parent == ids_.end()) {
                if (error) *error = "Prefab parent was not instantiated before child: " + node.localId;
                return false;
            }
            parentId = parent->second;
        }
        const std::string group = "Prefab:" + rootGuid_ + "/Parent:" + node.parentLocalId;
        const auto id = scene_.createEntity(kind, name, scene_.defaultLayerId(), transform,
                                            visible, {}, assetPath, group);
        if (!id.isValid()) {
            if (error) *error = "Scene rejected prefab entity: " + node.localId;
            return false;
        }
        created_.push_back(id);
        ids_.emplace(node.localId, id);
        if (parentId.isValid() && !scene_.setEntityParent(id, parentId)) {
            if (error) *error = "Irrlicht scene rejected prefab parent link: " + node.localId;
            return false;
        }
        if (auto* link = scene_.components().addComponent<core::PrefabInstanceComponent>(id)) {
            link->prefabGuid = rootGuid_;
            link->instanceGuid = instanceGuid_;
            link->localNodeId = node.localId;
            link->parentNodeId = node.parentLocalId;
            link->parentEntity = parentId;
        }
        applyKnownComponents(node, id);
        return true;
    }

    void endPrefab(bool committed) noexcept override {
        if (!committed) {
            // Children are destroyed first; this avoids recursive parent deletion
            // invalidating a later undo/journal operation.
            for (auto it = created_.rbegin(); it != created_.rend(); ++it) (void)scene_.destroyEntity(*it);
            if (committedIds_) committedIds_->clear();
        } else if (committedIds_) {
            *committedIds_ = created_;
        }
        created_.clear();
        if (!committed) ids_.clear();
    }

private:
    static bool finite(core::Vec3 v) noexcept {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    void applyKnownComponents(const prefab::PrefabNode& node, core::EntityId id) {
        if (const auto* c = findComponent(node, "IrrCry.RigidBody")) {
            if (auto* target = scene_.components().addComponent<core::RigidBodyComponent>(id)) {
                target->mass = static_cast<float>(numberProperty(c, "mass", target->mass));
                target->isStatic = boolProperty(c, "isStatic", target->isStatic);
                target->useGravity = boolProperty(c, "useGravity", target->useGravity);
                target->friction = static_cast<float>(numberProperty(c, "friction", target->friction));
                target->restitution = static_cast<float>(numberProperty(c, "restitution", target->restitution));
                target->halfExtents = vectorProperty(c, "halfExtents", target->halfExtents);
            }
        }
        if (const auto* c = findComponent(node, "IrrCry.TriggerVolume")) {
            if (auto* target = scene_.components().addComponent<core::TriggerVolumeComponent>(id)) {
                target->halfExtents = vectorProperty(c, "halfExtents", target->halfExtents);
                target->eventName = stringProperty(c, "eventName", target->eventName);
            }
        }
        if (const auto* c = findComponent(node, "IrrCry.AudioSource")) {
            if (auto* target = scene_.components().addComponent<core::AudioSourceComponent>(id)) {
                target->audioTrigger = stringProperty(c, "audioTrigger", target->audioTrigger);
                target->volume = static_cast<float>(numberProperty(c, "volume", target->volume));
                target->maxDistance = static_cast<float>(numberProperty(c, "maxDistance", target->maxDistance));
                target->loop = boolProperty(c, "loop", target->loop);
            }
        }
        if (const auto* c = findComponent(node, "IrrCry.AIBehavior")) {
            if (auto* target = scene_.components().addComponent<core::AIBehaviorComponent>(id)) {
                target->behaviorTreeName = stringProperty(c, "behaviorTree", target->behaviorTreeName);
                target->moveSpeed = static_cast<float>(numberProperty(c, "moveSpeed", target->moveSpeed));
                target->sightRange = static_cast<float>(numberProperty(c, "sightRange", target->sightRange));
                target->patrolTarget = vectorProperty(c, "patrolTarget", target->patrolTarget);
            }
        }
        if (const auto* c = findComponent(node, "IrrCry.ClothWind")) {
            if (auto* target = scene_.components().addComponent<core::ClothWindComponent>(id)) {
                target->windSensitivity = static_cast<float>(numberProperty(c, "windSensitivity", target->windSensitivity));
                target->damping = static_cast<float>(numberProperty(c, "damping", target->damping));
            }
        }
    }

    engine::IrrlichtSceneService& scene_;
    core::Vec3 worldOffset_{};
    std::vector<core::EntityId>* committedIds_{};
    std::string rootGuid_;
    std::string instanceGuid_;
    std::vector<core::EntityId> created_;
    std::unordered_map<std::string, core::EntityId> ids_;
};
} // namespace

bool instantiatePrefabAsset(const std::filesystem::path& assetPath,
                            engine::IrrlichtSceneService& scene,
                            prefab::Diagnostic* diagnostic) {
    return instantiatePrefabAsset(assetPath, scene, {}, nullptr, diagnostic);
}

bool instantiatePrefabAsset(const std::filesystem::path& assetPath,
                            engine::IrrlichtSceneService& scene,
                            const core::Vec3& worldOffset,
                            std::vector<core::EntityId>* createdEntityIds,
                            prefab::Diagnostic* diagnostic) {
    if (createdEntityIds) createdEntityIds->clear();
    prefab::PrefabDefinition requested;
    if (!prefab::load(assetPath, requested, diagnostic)) return false;

    prefab::PrefabRegistry registry;
    std::vector<prefab::PrefabDefinition> definitions;
    std::error_code ec;
    const auto folder = assetPath.parent_path().empty() ? std::filesystem::current_path() : assetPath.parent_path();
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
        if (ec) break;
        if (!entry.is_regular_file() || entry.path().extension() != ".eprefab") continue;
        prefab::PrefabDefinition definition;
        if (prefab::load(entry.path(), definition, nullptr)) definitions.push_back(std::move(definition));
    }
    bool loadedRequested = false;
    for (std::size_t pass = 0; pass <= definitions.size(); ++pass) {
        bool progress = false;
        for (auto it = definitions.begin(); it != definitions.end();) {
            if (registry.registerPrefab(*it, nullptr)) {
                if (it->guid == requested.guid) loadedRequested = true;
                it = definitions.erase(it); progress = true;
            } else {
                ++it;
            }
        }
        if (!progress) break;
    }
    if (!registry.find(requested.guid)) {
        if (!registry.registerPrefab(requested, diagnostic)) return false;
    } else {
        loadedRequested = true;
    }
    if (!loadedRequested && !registry.find(requested.guid)) return false;
    SceneSink sink(scene, worldOffset, createdEntityIds);
    return registry.instantiate(requested.guid, sink, diagnostic);
}

} // namespace irrcry::editor
