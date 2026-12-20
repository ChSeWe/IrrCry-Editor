#pragma once

#include "core/Types.h"
#include "animation/sprite/AnimatedSprite.h"
#include "engine/TileMap2D.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace irrcry::engine {

enum class Node2DKind : std::uint8_t {
    Node2D = 0,
    Sprite2D,
    AnimatedSprite2D,
    TileMapLayer,
    Parallax2D,
    Polygon2D,
    Line2D,
    CanvasGroup,
    CharacterBody2D,
    Area2D,
    PointLight2D,
    DirectionalLight2D,
    LightOccluder2D,
    NavigationRegion2D,
    NavigationObstacle2D,
    RemoteTransform2D,
    Camera2D,
    UIControlContainer,
    VFX2DEmitter
};

[[nodiscard]] inline std::string toString(Node2DKind kind) {
    switch (kind) {
        case Node2DKind::Node2D:             return "Node2D";
        case Node2DKind::Sprite2D:           return "Sprite2D";
        case Node2DKind::AnimatedSprite2D:   return "AnimatedSprite2D";
        case Node2DKind::TileMapLayer:       return "TileMapLayer";
        case Node2DKind::Parallax2D:         return "Parallax2D";
        case Node2DKind::Polygon2D:          return "Polygon2D";
        case Node2DKind::Line2D:             return "Line2D";
        case Node2DKind::CanvasGroup:        return "CanvasGroup";
        case Node2DKind::CharacterBody2D:    return "CharacterBody2D";
        case Node2DKind::Area2D:             return "Area2D";
        case Node2DKind::PointLight2D:       return "PointLight2D";
        case Node2DKind::DirectionalLight2D: return "DirectionalLight2D";
        case Node2DKind::LightOccluder2D:    return "LightOccluder2D";
        case Node2DKind::NavigationRegion2D: return "NavigationRegion2D";
        case Node2DKind::NavigationObstacle2D: return "NavigationObstacle2D";
        case Node2DKind::RemoteTransform2D:  return "RemoteTransform2D";
        case Node2DKind::Camera2D:           return "Camera2D";
        case Node2DKind::UIControlContainer: return "UIControlContainer";
        case Node2DKind::VFX2DEmitter:       return "VFX2DEmitter";
    }
    return "Node2D";
}

enum class SpriteSortPoint : std::uint8_t { Center, Pivot };
enum class TransparencySortMode : std::uint8_t { Orthographic, Perspective, CustomAxis };
struct SortingLayer2D { std::string name; int order{}; };
struct WorldTransform2D {
    core::Vec2 positionPx{};
    float rotationDeg{};
    core::Vec2 scale{1.0f, 1.0f};
    int zIndex{};
    bool ySortEnabled{};
};

struct SpriteFrameClip {
    std::string clipName{"Idle"};
    int frameCount{4};
    float fps{8.0f};
};

struct SpriteBone2D {
    std::string name{"Bone_0"};
    core::Vec2 localOffsetPx{0.0f, -18.0f};
    float angleDeg{0.0f};
};

struct AudioRandomizerSpec {
    std::vector<std::string> triggerPool{"Play_Step_01", "Play_Step_02"};
    float pitchMin{0.92f};
    float pitchMax{1.08f};
};

struct Node2DRecord {
    core::Node2DId id;
    core::Node2DId parentId; // Pure Godot Node-tree inheritance instead of GameObject-Component compulsion
    Node2DKind kind{Node2DKind::Node2D};
    std::string name{"Node2D"};
    bool visible{true};
    core::Transform2D transform;
    core::ColorRGBA modulate{255, 255, 255, 255};
    core::Vec2 sizePx{48.0f, 48.0f};

    // Sprite2D / AnimatedSprite2D / 9-Slicing / Normal+Specular / 2D Skinning / CanvasItem Shader
    std::string texturePath;
    std::string spriteFramesPath;
    std::shared_ptr<animation::sprite::SpriteFrames> spriteFrames;
    animation::sprite::Player spritePlayer;
    std::string sortingLayer{"Default"};
    int orderInLayer{0};
    SpriteSortPoint spriteSortPoint{SpriteSortPoint::Center};
    core::Vec2 spritePivotPx{0.0f, 0.0f};
    std::uint64_t sortingGroup{0};
    std::string normalMapPath;
    std::string specularMapPath;
    core::Rect2D nineSliceMargins{8.0f, 8.0f, 8.0f, 8.0f};
    bool nineSliceEnabled{false};
    std::string activeAnimClip{"Idle"};
    int currentAnimFrame{0};
    float animTimerSec{0.0f};
    std::vector<SpriteFrameClip> animClips;
    std::vector<SpriteBone2D> skinBones;
    std::string shader2DName{"DefaultCanvasItem"};
    float shaderTintIntensity{0.0f};

    // Parallax2D
    core::Vec2 parallaxScrollScale{0.5f, 0.5f};

    // Polygon2D & Line2D & LightOccluder2D
    std::vector<core::Vec2> polyPoints;
    float lineWidth{4.0f};
    std::string lineJointMode{"Round"};
    std::string lineCapMode{"Round"};
    bool lineTextureTiled{false};

    // CharacterBody2D & Area2D
    core::Vec2 velocityPx{0.0f, 0.0f};
    float gravityScale{1.0f};
    bool onFloor{false};
    bool overrideLocalGravity{false};
    float localGravityPx{240.0f};
    std::string areaSignalName{"OnArea2DEntered"};
    std::string animatorControllerName;

    // Light2D
    float lightRadiusPx{220.0f};
    float lightEnergy{1.0f};

    // RemoteTransform2D & Camera2D (Pixel-Perfect + Cinemachine blending)
    core::Node2DId remoteTargetId;
    bool pixelPerfectCamera{false};
    int cinemachinePriority{10};
    float cameraZoom{1.0f};

    // Godot UI Control Container + Theme (.tres) / Unity UXML-USS preset
    std::string uiLayoutMode{"VBoxContainer"};
    std::string uiThemeLabel{"DarkCryTheme.tres"};
    std::string uiSampleText{"HUD Panel | Score: 100"};

    // Embedded Script (.gd / C# style) + @export inspector overrides
    std::string scriptSource;
    std::unordered_map<std::string, std::string> scriptExportValues;
    std::string instancedTscnPath;
    std::string prefabVariantName;
};

/**
 * @brief Qt-free & Irrlicht-free Native 2D Engine Service (true pixel coordinates,
 *        Godot Node2D hierarchy, .tscn nested scenes, TileMap2D, CharacterBody2D
 *        move_and_slide + One-Way platforms, Area2D gravity zones, NavigationServer2D,
 *        RemoteTransform2D, YSort, Pixel-Perfect Camera2D, and Script2DVM runtime).
 */
class Scene2DService final {
public:
    using SpriteEventCallback = std::function<void(core::Node2DId, const std::string&)>;
    using AreaEventCallback = std::function<void(
        const std::string& signalName,
        core::Node2DId areaId,
        core::Node2DId bodyId,
        const std::string& phase
    )>;

    Scene2DService();

    void clear();
    void populateDefault2DScene();

    void setEventCallback(AreaEventCallback cb) { m_eventCallback = std::move(cb); }
    void setSpriteEventCallback(SpriteEventCallback cb) { m_spriteEventCallback = std::move(cb); }
    bool assignSpriteFrames(core::Node2DId id, std::shared_ptr<animation::sprite::SpriteFrames> frames, std::string path = {});
    bool loadSpriteFrames(core::Node2DId id, const std::string& path, std::string* error = nullptr);
    bool setNodeSorting(core::Node2DId id, const std::string& layer, int order, SpriteSortPoint point, core::Vec2 pivotPx = {}, std::uint64_t group = 0);
    void setSortingLayerOrder(const std::string& name, int order);
    void setTransparencySortMode(TransparencySortMode mode, core::Vec3 customAxis = {0,1,0});
    [[nodiscard]] std::vector<SortingLayer2D> sortingLayers() const;

    core::Node2DId createNode2D(
        Node2DKind kind,
        const std::string& name = {},
        core::Node2DId parentId = {},
        const core::Transform2D& tf = {},
        core::Node2DId forcedId = {}
    );
    bool destroyNode2D(core::Node2DId id);
    bool reparentNode2D(core::Node2DId id, core::Node2DId newParentId);

    [[nodiscard]] std::optional<Node2DRecord> getNode2D(core::Node2DId id) const;
    Node2DRecord* findNode2DMutable(core::Node2DId id);
    [[nodiscard]] std::vector<Node2DRecord> allNodes() const;
    [[nodiscard]] std::vector<Node2DRecord> childrenOf(core::Node2DId parentId) const;
    [[nodiscard]] std::vector<core::Node2DId> drawOrderSorted() const;

    [[nodiscard]] WorldTransform2D computeWorldTransform2D(core::Node2DId id) const;
    [[nodiscard]] core::Vec2 transformPointToWorldPx(core::Node2DId id, core::Vec2 localPointPx) const;
    [[nodiscard]] core::Vec2 computeWorldPositionPx(core::Node2DId id) const;
    [[nodiscard]] core::Rect2D computeWorldAabbPx(core::Node2DId id) const;
    bool setWorldPositionPx(core::Node2DId id, core::Vec2 worldPosition);
    [[nodiscard]] float computeEffectiveAlpha(core::Node2DId id) const;

    bool setNode2DPosition(core::Node2DId id, const core::Vec2& posPx);
    bool setNode2DVisible(core::Node2DId id, bool visible);
    bool setNode2DTransform(core::Node2DId id, const core::Transform2D& tf);
    bool setNode2DScript(core::Node2DId id, const std::string& scriptSource);
    bool setNode2DScriptExport(core::Node2DId id, const std::string& varName, const std::string& value);
    bool playSpriteAnim(core::Node2DId id, const std::string& clipName);
    bool stopSpriteAnim(core::Node2DId id);
    void advanceSpriteAnimations(float deltaSec);

    // --- 2D Physics & MoveAndSlide (One-Way Platforms + TileMap + Area2D Gravity) ---
    bool moveAndSlide2D(core::Node2DId id, const core::Vec2& velocityPxPerSec, float deltaSec);
    void step2DSimulation(float deltaSec, bool integrateCharacterBodies = true);
    void trigger2DStartScripts();

    [[nodiscard]] TileMap2D& tileMap() noexcept { return m_tileMap; }
    [[nodiscard]] const TileMap2D& tileMap() const noexcept { return m_tileMap; }
    [[nodiscard]] std::vector<core::Rect2D> collectNavObstaclesPx() const;

    // --- Camera2D & Cinemachine Blending ---
    void setActiveCamera2D(core::Node2DId camId, float blendSec = 0.35f);
    [[nodiscard]] core::Node2DId activeCamera2DId() const noexcept { return m_activeCameraId; }
    [[nodiscard]] core::Vec2 activeCameraCenterPx() const;

    // --- AudioStreamRandomizer ---
    [[nodiscard]] std::pair<std::string, float> pickRandomizedAudio(const AudioRandomizerSpec& spec);

    // --- Picking in Native Pixel Coordinates ---
    [[nodiscard]] core::Node2DId pickNode2DAtWorldPx(const core::Vec2& worldPx) const;

    // --- .tscn Nested Scene Save & Instancing ---
    bool saveTscnToFile(const std::string& filePath, core::Node2DId subtreeRoot = {}, std::string* outError = nullptr) const;
    core::Node2DId instantiateTscnFromFile(
        const std::string& filePath,
        core::Node2DId targetParent = {},
        const core::Vec2& offsetPx = {},
        std::string* outError = nullptr
    );

private:
    bool wouldCreateCycle(core::Node2DId id, core::Node2DId candidateParent) const;
    void resolveHorizontalTileCollisions(core::Node2DId bodyId, float previousWorldX);
    void resolveVerticalTileCollisions(core::Node2DId bodyId, float previousWorldY);

    std::uint64_t m_nextNumericId{1};
    std::vector<core::Node2DId> m_order;
    std::unordered_map<core::Node2DId, Node2DRecord> m_nodes;

    TileMap2D m_tileMap{42, 24, 32};
    AreaEventCallback m_eventCallback;
    SpriteEventCallback m_spriteEventCallback;
    std::unordered_map<std::string, int> m_sortingLayers{{"Background",-100},{"Terrain",-50},{"Default",0},{"Characters",10},{"Foreground",20},{"VFX",30}};
    TransparencySortMode m_transparencySortMode{TransparencySortMode::Orthographic};
    core::Vec3 m_customSortAxis{0.0f,1.0f,0.0f};
    std::unordered_map<core::Node2DId, std::unordered_set<core::Node2DId>> m_areaOverlaps;

    core::Node2DId m_activeCameraId;
    core::Vec2 m_blendedCameraCenterPx{420.0f, 340.0f};
    std::uint32_t m_rngState{0x13579BDFu};
};

} // namespace irrcry::engine
