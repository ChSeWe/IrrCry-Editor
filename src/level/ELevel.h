#pragma once
#include "assets_format/EAsset.h"
#include "core/Types.h"
#include "scripting/ScriptBindingRegistry.h"
#include "events/LevelEventSystem.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace irrcry::level {

enum class LevelMode : std::uint8_t { ThreeD = 0, TwoD, Hybrid };
[[nodiscard]] const char* toString(LevelMode mode) noexcept;
[[nodiscard]] std::optional<LevelMode> parseLevelMode(std::string_view text) noexcept;

/**
 * Component parameter value. Component serialization needs strings (event names,
 * audio triggers), so it uses its own value kind instead of the spec'd script
 * property types.
 */
struct ComponentParamValue final {
    enum class Kind : std::uint8_t { Int = 0, Float, Bool, Vec3, String, Guid };
    Kind kind{Kind::Int};
    std::int64_t intValue{};
    float floatValue{};
    bool boolValue{};
    core::Vec3 vec3Value;
    std::string textValue;
    assetfmt::Guid guidValue;
    friend bool operator==(const ComponentParamValue&, const ComponentParamValue&) noexcept = default;
};

/** A core component attached to a level entity (core::ComponentKind + typed params). */
struct LevelComponent final {
    std::uint8_t componentKind{}; // core::ComponentKind numeric value
    bool enabled{true};
    std::vector<std::pair<std::string, ComponentParamValue>> params;
};

/**
 * Full surface material for a level entity (format-level mirror of the editor's
 * engine::MaterialParams). Texture layer 0 is the diffuse/base texture; layers
 * 1..3 map to the further Irrlicht texture units. Colors are 0..255 channels.
 */
struct LevelMaterial final {
    std::string textureLayers[4];
    int diffuseR{217}, diffuseG{119}, diffuseB{36}, diffuseA{255};
    int ambientR{130}, ambientG{72}, ambientB{24};
    int specularR{240}, specularG{220}, specularB{190};
    int emissiveR{0}, emissiveG{0}, emissiveB{0};
    float shininess{32.0f};
    bool wireframe{false};
    bool lighting{true};
    bool backfaceCulling{true};
    bool transparent{false};
    bool operator==(const LevelMaterial&) const noexcept = default;
};

/** One entity of a level, carrying 2D/3D/hybrid metadata, script and prefab data. */
struct LevelEntity final {
    std::uint64_t id{};
    std::string name;
    std::uint32_t kind{}; // engine::EntityKind numeric value
    std::uint64_t layerId{};
    core::Transform transform;
    bool visible{true};

    // 2D/hybrid metadata (sorting layer stack + Y-sort)
    std::string sortingLayer;
    std::int32_t orderInLayer{0};
    bool ySort{false};

    // Parent linkage + source asset; parentId 0 means the scene root.
    std::uint64_t parentId{0};
    std::string assetPath;
    // Full material assignment (models get materials, not just diffuse textures).
    std::optional<LevelMaterial> material;

    std::vector<LevelComponent> components;

    // Rev. 11 script assignment; zero classGuid means "no script component".
    scripting::ScriptComponentData script;
    // CSSP stride hint: 0 = automatic, else 1/2/4/8.
    std::uint8_t strideHint{0};

    // Prefab instance; zero guid means "native entity".
    assetfmt::Guid prefabGuid;
    std::uint64_t prefabParentId{0};
    std::vector<std::pair<std::string, scripting::ScriptValue>> prefabOverrides;
};

/** Scene layer definition referenced by LevelEntity::layerId. */
struct LevelLayer final {
    std::uint64_t id{};
    std::string name;
    bool visible{true};
    bool frozen{false};
};

/** 2D render settings for 2D/hybrid levels. */
struct RenderSettings2D final {
    std::uint32_t pixelsPerUnit{32};
    float cameraWidth{19.2f};
    float cameraHeight{10.8f};
    int ambientR{40}, ambientG{44}, ambientB{60};
    bool ySortGlobal{false};
    bool operator==(const RenderSettings2D&) const noexcept = default;
};

/** Streaming sub-level reference. */
struct SubLevelRef final {
    std::string path;
    bool enabled{true};
    core::Vec3 offset;
};

/** Decoupled tile cell encoding; flags: bit0 physicsSolid, bit1 oneWayPlatform, bit2 !navWalkable. */
struct LevelTileCell final {
    std::int32_t tileId{};
    std::uint8_t bitmask{};
    std::uint8_t flags{};
    bool operator==(const LevelTileCell&) const noexcept = default;
};

struct LevelTileMap final {
    std::string name;
    std::uint32_t cellSizePx{32};
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<LevelTileCell> cells; // row-major, width*height
};

/**
 * Rev. 11 level authoring document (.elevel). The serialized form is readable,
 * Git-diff friendly JSON with a stable key order; the cooked .elbin is produced
 * from this document.
 */
struct LevelEnvironment final {
    float timeOfDay{13.5f};
    float fogStart{35.0f};
    float fogEnd{140.0f};
    float fogDensity{0.01f};
    bool fogEnabled{true};
    int fogR{30}, fogG{36}, fogB{46};
    core::Vec3 wind{1.5f, 0.0f, 0.5f};
};

struct LevelTerrain final {
    bool visible{false};
    std::string heightData;
    std::string paintData;
};

struct LevelDocument final {
    std::string name;
    assetfmt::Guid levelGuid;
    LevelEnvironment environment;
    LevelTerrain terrain;
    LevelMode mode{LevelMode::ThreeD};
    std::uint16_t sectorSize{64}; // world partition sector size: 64 or 128 metres
    std::vector<LevelEntity> entities;
    std::vector<LevelLayer> layers;
    RenderSettings2D renderSettings2D;
    std::vector<SubLevelRef> subLevels;
    std::vector<LevelTileMap> tilemaps;
    // RPG-style event pages are serialized directly into this level document.
    std::vector<events::LevelEvent> events;
};

/**
 * Parses .elevel JSON. When registry is given, script property values are typed
 * against the referenced class's SerializeFields (allowing whole-number literals
 * for float fields); without it, JSON types are inferred (Int for integers, Float
 * otherwise), which is enough for cooking.
 */
bool parseELevel(std::string_view json, LevelDocument& out,
                 const scripting::ScriptBindingRegistry* registry = nullptr, std::string* error = nullptr);
[[nodiscard]] std::string serializeELevel(const LevelDocument& document);
bool loadELevel(const std::filesystem::path& file, LevelDocument& out,
                const scripting::ScriptBindingRegistry* registry = nullptr, std::string* error = nullptr);
bool saveELevel(const std::filesystem::path& file, const LevelDocument& document, std::string* error = nullptr);

} // namespace irrcry::level
