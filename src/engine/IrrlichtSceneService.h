#pragma once

#include "core/ComponentSystem.h"
#include "core/SceneBridge.h"
#include "core/Types.h"
#include "core/EntityManager.h"
#include "engine/AIService.h"
#include "engine/EnvironmentSettings.h"
#include "engine/AudioService.h"
#include "engine/IrrlichtPhysicsBridge.h"
#include "engine/PhysicsService.h"
#include "engine/Scene2DService.h"
#include "engine/TerrainService.h"
#include "engine/TrackViewService.h"
#include "runtime/ParticleSystem.h"
#include "events/LevelEventSystem.h"
#if IRRCRY_ENABLE_CSSP_SCHEDULER
#include "streaming/cssp/CsspEntitySync.h"
#include <functional>
#include <memory>
#include <span>
#endif
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
#include "level/ELevel.h"
#include "scripting/ScriptBindingRegistry.h"
#include <unordered_map>
#endif

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irr {
namespace video {
class IVideoDriver;
}
namespace scene {
class ICameraSceneNode;
class ISceneManager;
class ISceneNode;
class IAnimatedMeshSceneNode;
}
} // namespace irr

namespace irrcry::engine {

enum class EntityKind : std::uint8_t {
    Empty = 0,
    Cube,
    Sphere,
    PointLight,
    Cylinder,
    Plane,
    WaterVolume,
    ParticleEmitter,
    Decal,
    MeshAsset
};

enum class GizmoMode : std::uint8_t {
    Select = 0,
    Move,
    Rotate,
    Scale
};

enum class GizmoAxis : std::uint8_t {
    None = 0,
    X,
    Y,
    Z
};

struct MaterialParams {
    int diffuseR{217}, diffuseG{119}, diffuseB{36}, diffuseA{255};
    int ambientR{130}, ambientG{72}, ambientB{24};
    int specularR{240}, specularG{220}, specularB{190};
    int emissiveR{0}, emissiveG{0}, emissiveB{0};
    float shininess{32.0f};
    bool wireframe{false};
    bool lighting{true};
    bool backfaceCulling{true};
    bool transparent{false};
    std::string texturePath;
    // Rev. 12 full texture stack. texturePath remains layer 0 (diffuse) so all
    // existing code keeps working; layers 1..3 are further texture units
    // (normal/specular map, detail ...).
    std::string texturePaths[4];
    [[nodiscard]] const std::string& textureLayer(int layer) const {
        return layer <= 0 ? texturePath : texturePaths[layer];
    }
    void setTextureLayer(int layer, const std::string& path) {
        if (layer <= 0) texturePath = path;
        else texturePaths[layer] = path;
    }
};

struct SceneStats {
    int fps{0};
    int primitiveCount{0};
    std::size_t entityCount{0};
    std::size_t activeAudioTriggers{0};
    std::string activeAudioBackend;
};

struct SceneLayer {
    core::LayerId id;
    std::string name;
    bool visible{true};
    bool frozen{false};
};

struct SceneEntityRecord {
    core::EntityId id;
    core::LayerId layerId;
    core::EntityId parentId; // Local transform parent; invalid means the scene root.
    EntityKind kind{EntityKind::Empty};
    std::string name;
    std::string groupName;
    std::string assetPath;
    bool visible{true};
    core::Transform transform;
    MaterialParams material;
};

[[nodiscard]] inline std::string toString(EntityKind kind) {
    switch (kind) {
        case EntityKind::Empty:           return "Empty";
        case EntityKind::Cube:            return "Cube";
        case EntityKind::Sphere:           return "Sphere";
        case EntityKind::PointLight:      return "PointLight";
        case EntityKind::Cylinder:        return "Cylinder";
        case EntityKind::Plane:           return "Plane";
        case EntityKind::WaterVolume:     return "WaterVolume";
        case EntityKind::ParticleEmitter: return "ParticleEmitter";
        case EntityKind::Decal:           return "Decal";
        case EntityKind::MeshAsset:       return "MeshAsset";
    }
    return "Unknown";
}

#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
/** std::hash for core::EntityId maps (Rev. 11 script/stride lookups). */
struct EntityIdHasher final {
    std::size_t operator()(core::EntityId id) const noexcept {
        return std::hash<std::uint64_t>{}(id.value);
    }
};
#endif

/**
 * @brief Qt-free bridge managing all Irrlicht scene nodes via logical EntityId/LayerId,
 *        plus Components, Terrain, Physics, AI, TrackView, Audio, Environment, Prefabs, and Level XML.
 */
class IrrlichtSceneService final : public core::ISceneBridge {
public:
    IrrlichtSceneService() = default;
    ~IrrlichtSceneService();

    IrrlichtSceneService(const IrrlichtSceneService&) = delete;
    IrrlichtSceneService& operator=(const IrrlichtSceneService&) = delete;

    void attachIrrlicht(irr::scene::ISceneManager* smgr, irr::video::IVideoDriver* driver);
    void detachIrrlicht();

    [[nodiscard]] bool isAttached() const noexcept {
        return m_smgr != nullptr && m_driver != nullptr;
    }

    void populateDefaultScene();
    void clearScene();

    // --- Layer Management ---
    core::LayerId createLayer(const std::string& name, core::LayerId forcedId = {});
    bool setLayerVisible(core::LayerId layerId, bool visible);
    bool setLayerFrozen(core::LayerId layerId, bool frozen);
    [[nodiscard]] std::optional<SceneLayer> getLayer(core::LayerId layerId) const;
    [[nodiscard]] std::vector<SceneLayer> layers() const;
    [[nodiscard]] core::LayerId defaultLayerId() const noexcept { return m_defaultLayerId; }

    // --- Entity Lifecycle ---
    core::EntityId createEntity(
        EntityKind kind,
        const std::string& name,
        core::LayerId layerId = {},
        const core::Transform& transform = {},
        bool visible = true,
        core::EntityId forcedId = {},
        const std::string& assetPath = {},
        const std::string& groupName = {}
    );
    bool destroyEntity(core::EntityId entityId);
    bool restoreEntity(const SceneEntityRecord& snapshot);

    // --- Entity Properties & PBR Material ---
    bool setEntityName(core::EntityId entityId, const std::string& name);
    bool setEntityVisible(core::EntityId entityId, bool visible) override;
    bool setEntityTransform(core::EntityId entityId, const core::Transform& transform);
    /**
     * Set a logical transform parent and mirror it to Irrlicht's ISceneNode tree.
     * Entity transforms are local to their parent; hierarchy cycles are rejected.
     */
    bool setEntityParent(core::EntityId childId, core::EntityId parentId);
    bool clearEntityParent(core::EntityId childId);
    [[nodiscard]] std::optional<core::EntityId> getEntityParent(core::EntityId childId) const override;
    [[nodiscard]] std::optional<core::Vec3> getEntityScale(core::EntityId id) const override;
    bool setEntityScale(core::EntityId id, const core::Vec3& scale) override;
    [[nodiscard]] std::vector<core::EntityId> getEntityChildren(core::EntityId parentId) const;
    bool setEntityLayer(core::EntityId entityId, core::LayerId layerId);
    bool setEntityGroup(core::EntityId entityId, const std::string& groupName);
    bool setEntityMaterial(core::EntityId entityId, const MaterialParams& mat);
    /** Applies the authored emitter rate/lifetime/speed/bounds to a native Irrlicht particle node. */
    bool setParticleEmitterProfile(core::EntityId entityId, const runtime::ParticleEmitterConfig& config, core::Vec3 extents);

    // Native 3D animated-mesh playback bridge. Works with Irrlicht animated
    // mesh formats (including skeletal formats supported by the active loader).
    // Named MD2 clips are resolved by the loader; other formats play their full
    // frame range. Notify frames are authored in mesh-frame coordinates.
    struct AnimationNotify { int frame{}; std::string name; std::string payload; };
    using AnimationNotifyCallback = std::function<void(core::EntityId, const std::string&, const std::string&)>;
    bool playEntityAnimation(core::EntityId entityId, const std::string& clipName, float speed = 24.0f, bool loop = true);
    bool stopEntityAnimation(core::EntityId entityId);
    bool setEntityAnimationNotifies(core::EntityId entityId, std::vector<AnimationNotify> notifies);
    void setAnimationNotifyCallback(AnimationNotifyCallback callback) { m_animationNotifyCallback = std::move(callback); }
    void tickEntityAnimations();

    // --- core::ISceneBridge ---
    [[nodiscard]] std::optional<core::Vec3> getEntityPosition(core::EntityId id) const override;
    bool setEntityPosition(core::EntityId id, const core::Vec3& pos) override;
    [[nodiscard]] std::optional<core::Vec3> getEntityRotation(core::EntityId id) const override;
    bool setEntityRotation(core::EntityId id, const core::Vec3& rotDeg) override;
    [[nodiscard]] std::optional<bool> isEntityVisible(core::EntityId id) const override;

    bool applyPhysicsImpulse(core::EntityId id, const core::Vec3& impulse) override;
    bool addPhysicsForce3D(core::EntityId id, const core::Vec3& force) override;
    bool setPhysicsLinearVelocity3D(core::EntityId id, const core::Vec3& velocity) override;
    [[nodiscard]] RaycastResult3D raycastPhysics3D(const core::Vec3& origin, const core::Vec3& dir, float maxDistance) override;
    bool applyPhysicsImpulse2D(core::Node2DId id, const core::Vec2& impulsePx) override;
    bool setPhysicsVelocity2D(core::Node2DId id, const core::Vec2& velocityPxPerSec) override;
    [[nodiscard]] std::optional<core::Vec3> getPhysicsVelocity3D(core::EntityId id) const override;
    [[nodiscard]] std::optional<core::Vec2> getPhysicsVelocity2D(core::Node2DId id) const override;
    [[nodiscard]] bool isPhysicsGrounded3D(core::EntityId id) const override;
    [[nodiscard]] bool isPhysicsGrounded2D(core::Node2DId id) const override;

    bool playAudioTrigger(const std::string& triggerName, core::EntityId sourceEntity = {}) override;
    bool stopAudioTrigger(const std::string& triggerName) override;
    void setEnvironmentTimeOfDay(float hours0To24) override;
    void showHudMessage(const std::string& text, float durationSec = 3.0f) override;
    bool setAITarget(core::EntityId id, const core::Vec3& target) override;
    bool setEntityBehaviorTree(core::EntityId id, authoring::behavior::Tree tree, authoring::behavior::Blackboard blackboard = {});

    // --- 2D Native Pixel Engine & Unity Workflow (core::ISceneBridge) ---
    [[nodiscard]] std::optional<core::Vec2> getNode2DPosition(core::Node2DId id) const override;
    bool setNode2DPosition(core::Node2DId id, const core::Vec2& posPx) override;
    bool setNode2DVisible(core::Node2DId id, bool visible) override;
    bool moveAndSlide2D(core::Node2DId id, const core::Vec2& velocityPxPerSec, float deltaSec) override;
    bool playSpriteAnim2D(core::Node2DId id, const std::string& clipName) override;
    bool stopSpriteAnim2D(core::Node2DId id);
    bool setTile2D(core::Node2DId tileMapId, int cellX, int cellY, int tileId) override;
    bool playAudioRandomizer(const std::string& triggerCsv, float pitchMin, float pitchMax) override;
    bool setAnimatorFloat(const std::string& controllerName, const std::string& param, float value) override;
    bool triggerAnimatorEvent(const std::string& controllerName, const std::string& triggerName) override;
    bool switchVirtualCamera2D(core::Node2DId camId, float blendSec) override;
    bool setShader2DUniform(core::Node2DId id, const std::string& uniformName, float value) override;

    [[nodiscard]] std::optional<SceneEntityRecord> getEntity(core::EntityId entityId) const;
    [[nodiscard]] std::vector<SceneEntityRecord> entities() const;
    [[nodiscard]] std::vector<SceneEntityRecord> entitiesInLayer(core::LayerId layerId) const;
    [[nodiscard]] std::size_t entityCount() const noexcept { return m_entities.size(); }

    // --- Subsystems Access ---
    [[nodiscard]] core::ComponentRegistry& components() noexcept { return m_components; }
    [[nodiscard]] const core::ComponentRegistry& components() const noexcept { return m_components; }
    [[nodiscard]] TerrainService& terrain() noexcept { return m_terrain; }
    [[nodiscard]] const TerrainService& terrain() const noexcept { return m_terrain; }
    [[nodiscard]] PhysicsService& physics() noexcept { return m_physics; }
    [[nodiscard]] IrrlichtPhysicsBridge& physicsBridge() noexcept { return m_physicsBridge; }
    [[nodiscard]] const IrrlichtPhysicsBridge& physicsBridge() const noexcept { return m_physicsBridge; }
    [[nodiscard]] AIService& ai() noexcept { return m_ai; }
    [[nodiscard]] AudioService& audio() noexcept { return m_audio; }
    [[nodiscard]] TrackViewService& trackView() noexcept { return m_trackView; }
    [[nodiscard]] Scene2DService& scene2D() noexcept { return m_scene2D; }
    [[nodiscard]] const Scene2DService& scene2D() const noexcept { return m_scene2D; }

    // --- Environment & HUD ---
    void applyEnvironment(const EnvironmentSettings& settings);
    [[nodiscard]] const EnvironmentSettings& environment() const noexcept { return m_environment; }
    [[nodiscard]] std::tuple<int, int, int> skyClearColorRgb() const;

    void tickHudTimer(float deltaSec);
    [[nodiscard]] std::string activeHudMessage() const;

    // --- Simulation Stepping ---
    void resetSimulation();
    void stopSimulation();
    void rebuildAINavMesh();
    void stepSimulation(float deltaSec);
    void renderPhysicsDebugOverlay() const;

#if IRRCRY_ENABLE_CSSP_SCHEDULER
    // --- Rev. 10 CSSP open-world gameplay ticking ---
    /**
     * Binds an open-world CSSP scheduler (e.g. OpenWorldRuntime::csspScheduler()).
     * Each stepSimulation() registers/updates all scene entities in the scheduler and
     * forwards the due entity ids to tickHandler for gameplay ticking. Entities missing
     * from the scene leave the scheduler automatically on the next step.
     */
    void setCsspScheduler(
        streaming::cssp::ChronoStrideScheduler* scheduler,
        std::function<void(std::span<const std::uint64_t>)> tickHandler);
    /** The camera position CSSP uses for stride classification; update per frame. */
    void setCsspCameraPosition(core::Vec3 camera) noexcept;
    /** Marks the entity that represents the local player (always stride 1). */
    void setCsspPlayerEntity(core::EntityId id) noexcept;
    /** Promotes a physics-contact/interaction participant to stride 1 immediately. */
    bool promoteCsspEntity(core::EntityId id, const std::string& reason);
    [[nodiscard]] std::size_t csspTrackedCount() const noexcept;
#endif

    // --- Grouping & Prefabs & Level XML ---
    void assignGroup(const std::string& groupName, const std::vector<core::EntityId>& memberIds);
    bool savePrefabToFile(const std::vector<core::EntityId>& memberIds, const std::string& filePath,
                          std::string* outError = nullptr, bool detachExternalParents = false) const;
    std::vector<core::EntityId> instantiatePrefabFromFile(const std::string& filePath, const core::Vec3& offset, std::string* outError = nullptr);

    bool saveLevelToFile(const std::string& filePath, std::string* outError = nullptr) const;
    bool loadLevelFromFile(const std::string& filePath, std::string* outError = nullptr);
    void setLevelEvents(std::vector<events::LevelEvent> events) { m_levelEvents = std::move(events); }
    [[nodiscard]] const std::vector<events::LevelEvent>& levelEvents() const noexcept { return m_levelEvents; }

#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    // --- Rev. 11 .elevel / .elbin level formats ---
    /**
     * Loads a .elevel authoring document (or a .elbin cooked binary) into the scene:
     * entities (with components), CSSP stride hints, tilemaps and per-entity script
     * assignments. Script classes must be registered in scriptRegistry() beforehand
     * so SerializeField overrides can be typed.
     */
    bool loadELevelFile(const std::string& filePath, std::string* outError = nullptr);
    /** Shared script binding registry backing .eclass/.elevel loading. */
    [[nodiscard]] scripting::ScriptBindingRegistry& scriptRegistry() noexcept { return m_scriptRegistry; }
    /** Script assignments of loaded entities, keyed by entity (empty = no script). */
    [[nodiscard]] const std::unordered_map<core::EntityId, scripting::ScriptComponentData, EntityIdHasher>&
        scriptComponents() const noexcept { return m_scriptComponents; }
    /** Per-entity CSSP stride hints from .elevel STRD (0 = automatic). */
    [[nodiscard]] const std::unordered_map<core::EntityId, std::uint8_t, EntityIdHasher>&
        csspStrideHints() const noexcept { return m_csspStrideHints; }
    /** Applies one .elevel component (typed param names) to an entity. */
    void applyLevelComponent(core::EntityId id, const level::LevelComponent& component);
#endif

    // --- Picking, Gizmos & Viewport Helpers ---
    [[nodiscard]] core::EntityId pickEntityAtScreenPos(
        int physicalX,
        int physicalY,
        irr::scene::ICameraSceneNode* cameraOverride = nullptr
    ) const;
    [[nodiscard]] GizmoAxis pickGizmoAxis(
        core::EntityId selectedId,
        int physicalX,
        int physicalY,
        irr::scene::ICameraSceneNode* cameraOverride = nullptr
    ) const;
    [[nodiscard]] bool computeRayFromScreen(
        int physicalX,
        int physicalY,
        core::Vec3& outOrigin,
        core::Vec3& outDir,
        irr::scene::ICameraSceneNode* cameraOverride = nullptr
    ) const;
    [[nodiscard]] bool isEntityEffectivelyVisible(core::EntityId entityId) const;

    void updateDemoAnimation(float deltaSec, bool spinDefaultCube);
    void renderSelectionHighlight(core::EntityId selectedId, GizmoMode gizmoMode, GizmoAxis hotAxis = GizmoAxis::None) const;
    [[nodiscard]] SceneStats collectStats() const;

private:
    irr::scene::ISceneNode* spawnIrrlichtNode(SceneEntityRecord& record);
    void applyTransformToNode(irr::scene::ISceneNode* node, const core::Transform& transform) const;
    void applyMaterialToNode(irr::scene::ISceneNode* node, const MaterialParams& mat) const;
    void applyVisibilityToNode(const SceneEntityRecord& record) const;
    [[nodiscard]] core::EntityId resolveEntityFromNode(irr::scene::ISceneNode* node) const;

    irr::scene::ISceneManager* m_smgr{nullptr};
    irr::video::IVideoDriver*  m_driver{nullptr};

    core::EntityManager m_entityRegistry;
    std::uint64_t m_nextLayerNumericId{1};
    core::LayerId m_defaultLayerId;
    core::EntityId m_demoCubeId;

    std::vector<core::LayerId> m_layerOrder;
    std::unordered_map<core::LayerId, SceneLayer> m_layers;

    std::vector<core::EntityId> m_entityOrder;
    std::unordered_map<core::EntityId, SceneEntityRecord> m_entities;

    std::unordered_map<core::EntityId, irr::scene::ISceneNode*> m_entityToNode;
    std::unordered_map<irr::scene::ISceneNode*, core::EntityId> m_nodeToEntity;
    struct AnimationPlaybackState { std::string clip; int previousFrame{-1}; int startFrame{}; int endFrame{}; bool loop{true}; std::vector<AnimationNotify> notifies; std::size_t nextNotify{}; };
    std::unordered_map<core::EntityId, AnimationPlaybackState> m_animationPlayback;
    AnimationNotifyCallback m_animationNotifyCallback;

    core::ComponentRegistry m_components;
    TerrainService   m_terrain;
    PhysicsService   m_physics;
    IrrlichtPhysicsBridge m_physicsBridge;
    AIService        m_ai;
    AudioService     m_audio;
    TrackViewService m_trackView;
    std::vector<events::LevelEvent> m_levelEvents;
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    mutable assetfmt::Guid m_levelGuid;
#endif
    Scene2DService   m_scene2D;
    EnvironmentSettings m_environment;

    std::string m_hudMessage;
    float m_hudMessageRemainingSec{0.0f};

#if IRRCRY_ENABLE_CSSP_SCHEDULER
    streaming::cssp::ChronoStrideScheduler* m_csspScheduler{nullptr};
    std::unique_ptr<streaming::cssp::CsspEntitySync> m_csspSync;
    std::function<void(std::span<const std::uint64_t>)> m_csspTickHandler;
    core::Vec3 m_csspCamera;
    core::EntityId m_csspPlayer;
    std::uint64_t m_csspFrame{};
    std::vector<streaming::cssp::GameplayEntityState> m_csspStates;
#endif

#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    scripting::ScriptBindingRegistry m_scriptRegistry;
    std::unordered_map<core::EntityId, scripting::ScriptComponentData, EntityIdHasher> m_scriptComponents;
    std::unordered_map<core::EntityId, std::uint8_t, EntityIdHasher> m_csspStrideHints;
#endif
};

} // namespace irrcry::engine
