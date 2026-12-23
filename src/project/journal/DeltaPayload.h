#pragma once
#include "core/Types.h"
#include "project/journal/DeltaJournal.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::project::journal {

/**
 * Rev. 10 editor delta payloads. The generic DeltaJournal stores opaque bytes per
 * (entity, kind, key); these helpers define the editor entity serialization so every
 * editor mutation site writes the same format and the recovery path can apply it back.
 * All payloads are JSON objects; transforms use exact float values (JSON doubles
 * round-trip IEEE-754 single precision without loss).
 */
inline constexpr std::string_view kKeyTransform="transform";
inline constexpr std::string_view kKeyName="name";
inline constexpr std::string_view kKeyVisible="visible";
inline constexpr std::string_view kKeyLayer="layer";
inline constexpr std::string_view kKeyEntityCreate="entity.create";
inline constexpr std::string_view kKeyMaterial="material";

/** Complete editor entity state, used by create/delete journal records. */
/**
 * Material state mirrored from the editor's engine::MaterialParams. The journal
 * layer stays engine-free; the editor converts at the boundary.
 */
struct JournalMaterial {
    int diffuseR{217}, diffuseG{119}, diffuseB{36}, diffuseA{255};
    int ambientR{130}, ambientG{72}, ambientB{24};
    int specularR{240}, specularG{220}, specularB{190};
    int emissiveR{0}, emissiveG{0}, emissiveB{0};
    float shininess{32.0f};
    bool wireframe{false};
    bool lighting{true};
    bool backfaceCulling{true};
    bool transparent{false};
    std::string textures[4];
    bool operator==(const JournalMaterial&) const noexcept = default;
};

struct EntitySnapshot {
    std::uint64_t entityId{};
    std::uint32_t kind{}; // engine::EntityKind numeric value
    std::string name;
    std::uint64_t layerId{};
    std::uint64_t parentId{}; // 0 = scene root
    core::Transform transform;
    bool visible{true};
    std::string assetPath;
    std::string groupName;
    std::optional<JournalMaterial> material;
};

enum class PrefabBatchOperation : std::uint8_t { Create = 1, Delete = 2 };
struct PrefabBatchDelta final {
    PrefabBatchOperation operation{PrefabBatchOperation::Create};
    std::vector<EntitySnapshot> entities;
};

[[nodiscard]] std::vector<std::byte> serializeTransform(const core::Transform& transform);
[[nodiscard]] std::optional<core::Transform> parseTransform(const std::vector<std::byte>& payload);

[[nodiscard]] std::vector<std::byte> serializeEntityName(std::string_view name);
[[nodiscard]] std::optional<std::string> parseEntityName(const std::vector<std::byte>& payload);

[[nodiscard]] std::vector<std::byte> serializeEntityVisible(bool visible);
[[nodiscard]] std::optional<bool> parseEntityVisible(const std::vector<std::byte>& payload);

[[nodiscard]] std::vector<std::byte> serializeLayerChange(std::uint64_t layerId);
[[nodiscard]] std::optional<std::uint64_t> parseLayerChange(const std::vector<std::byte>& payload);

[[nodiscard]] std::vector<std::byte> serializeEntitySnapshot(const EntitySnapshot& snapshot);
[[nodiscard]] std::optional<EntitySnapshot> parseEntitySnapshot(const std::vector<std::byte>& payload);
[[nodiscard]] std::vector<std::byte> serializePrefabBatch(PrefabBatchOperation operation,
                                                           const std::vector<EntitySnapshot>& entities,
                                                           std::string* error = nullptr);
[[nodiscard]] std::optional<PrefabBatchDelta> parsePrefabBatch(const std::vector<std::byte>& payload,
                                                               std::string* error = nullptr);

/** Record factories for the editor mutation sites; sequence numbers are assigned by append(). */
[[nodiscard]] DeltaRecord makeTransformRecord(std::uint64_t entityId, const core::Transform& transform);
[[nodiscard]] DeltaRecord makeNameRecord(std::uint64_t entityId, std::string_view name);
[[nodiscard]] DeltaRecord makeVisibleRecord(std::uint64_t entityId, bool visible);
[[nodiscard]] DeltaRecord makeLayerRecord(std::uint64_t entityId, std::uint64_t layerId);
[[nodiscard]] DeltaRecord makeEntityCreateRecord(const EntitySnapshot& snapshot);
[[nodiscard]] std::vector<std::byte> serializeMaterialChange(const JournalMaterial& material);
[[nodiscard]] std::optional<JournalMaterial> parseMaterialChange(const std::vector<std::byte>& payload);
[[nodiscard]] DeltaRecord makeMaterialRecord(std::uint64_t entityId, const JournalMaterial& material);
[[nodiscard]] DeltaRecord makeEntityDeleteRecord(std::uint64_t entityId);
[[nodiscard]] DeltaRecord makePrefabBatchRecord(PrefabBatchOperation operation,
                                                const std::vector<EntitySnapshot>& entities);
/** Generic atomic entity subtree transaction, sharing the stable batch payload schema. */
[[nodiscard]] DeltaRecord makeEntityBatchRecord(PrefabBatchOperation operation,
                                                const std::vector<EntitySnapshot>& entities);

} // namespace irrcry::project::journal
