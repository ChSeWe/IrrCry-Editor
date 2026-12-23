#include "level/Elbin.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>

#if defined(IRRCRY_LEVEL_HAVE_LZ4)
#include <lz4.h>
#endif
#if defined(IRRCRY_LEVEL_HAVE_ZSTD)
#include <zstd.h>
#endif

namespace irrcry::level::elbin {
namespace {

// Fixed record sizes; every record is a multiple of 16 bytes.
constexpr std::uint32_t MetaRecordBytes = 48;
constexpr std::uint32_t EnttRecordBytes = 80;
constexpr std::uint32_t CompRecordBytes = 32;
constexpr std::uint32_t CompParamBytes = 32;
constexpr std::uint32_t PrefRecordBytes = 48;
constexpr std::uint32_t PrefOverrideBytes = 48;
constexpr std::uint32_t GridHeaderBytes = 32;
constexpr std::uint32_t StrdRecordBytes = 16;
constexpr std::uint32_t ScrpClassBytes = 32;
constexpr std::uint32_t ScrpPropertyBytes = 8;
constexpr std::uint32_t ScrpInstanceBytes = 32;
constexpr std::uint32_t ScrpBlobEntryBytes = 32;
// Rev. 12 additive chunks (readers that do not know them simply skip them).
constexpr std::uint32_t LayrRecordBytes = 32;
constexpr std::uint32_t EnteRecordBytes = 32;
constexpr std::uint32_t MatrRecordBytes = 112;
constexpr std::uint32_t R2dsRecordBytes = 32;
constexpr std::uint32_t SublRecordBytes = 32;
constexpr std::uint32_t EvntRecordBytes = 32;
constexpr std::uint32_t EvntPageBytes = 16;
constexpr std::uint32_t EvntCondBytes = 32;
constexpr std::uint32_t EvntCmdBytes = 64;

struct ByteWriter final {
    std::vector<std::byte> bytes;
    void u8(std::uint8_t v) { bytes.push_back(static_cast<std::byte>(v)); }
    void u16(std::uint16_t v) { for (unsigned i = 0; i < 2; ++i) bytes.push_back(static_cast<std::byte>((v >> (i * 8)) & 0xff)); }
    void u32(std::uint32_t v) { for (unsigned i = 0; i < 4; ++i) bytes.push_back(static_cast<std::byte>((v >> (i * 8)) & 0xff)); }
    void u64(std::uint64_t v) { for (unsigned i = 0; i < 8; ++i) bytes.push_back(static_cast<std::byte>((v >> (i * 8)) & 0xff)); }
    void f32(float v) { std::uint32_t bits = 0; std::memcpy(&bits, &v, 4); u32(bits); }
    void f64(double v) { std::uint64_t bits = 0; std::memcpy(&bits, &v, 8); u64(bits); }
    void raw(std::span<const std::byte> data) { bytes.insert(bytes.end(), data.begin(), data.end()); }
    void guid(const assetfmt::Guid& g) { raw(std::span<const std::byte>{reinterpret_cast<const std::byte*>(g.bytes.data()), 16}); }
    void zero(std::size_t count) { bytes.insert(bytes.end(), count, std::byte{0}); }
    void padTo(std::uint32_t alignment) { while (bytes.size() % alignment != 0) bytes.push_back(std::byte{0}); }
    void patchU32(std::size_t at, std::uint32_t v) {
        for (unsigned i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::byte>((v >> (i * 8)) & 0xff);
    }
};

struct ByteReader final {
    const std::byte* data{};
    std::size_t size{};
    std::size_t pos{};
    explicit ByteReader(std::span<const std::byte> span) : data(span.data()), size(span.size()) {}

    [[noreturn]] void fail(const char* what) const { throw std::runtime_error(std::string(".elbin ") + what); }
    std::span<const std::byte> take(std::size_t count) {
        if (pos + count > size) fail("read past chunk end");
        const auto* begin = data + pos;
        pos += count;
        return {begin, count};
    }
    std::uint8_t u8() { return static_cast<std::uint8_t>(take(1)[0]); }
    std::uint16_t u16() { auto b = take(2); std::uint16_t v = 0; for (unsigned i = 0; i < 2; ++i) v |= static_cast<std::uint16_t>(static_cast<unsigned char>(b[i])) << (i * 8); return v; }
    std::uint32_t u32() { auto b = take(4); std::uint32_t v = 0; for (unsigned i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(b[i])) << (i * 8); return v; }
    std::uint64_t u64() { auto b = take(8); std::uint64_t v = 0; for (unsigned i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(static_cast<unsigned char>(b[i])) << (i * 8); return v; }
    float f32() { const std::uint32_t bits = u32(); float v = 0.0f; std::memcpy(&v, &bits, 4); return v; }
    double f64() { const std::uint64_t bits = u64(); double v = 0.0; std::memcpy(&v, &bits, 8); return v; }
    assetfmt::Guid readGuid() {
        assetfmt::Guid g;
        const auto bytes = take(16);
        std::memcpy(g.bytes.data(), bytes.data(), 16);
        return g;
    }
    std::string string(std::uint32_t offset, std::uint32_t length, std::size_t tableOffset, std::size_t tableSize) {
        if (static_cast<std::size_t>(offset) + length > tableSize) fail("string out of table bounds");
        const auto* begin = data + tableOffset + offset;
        return std::string(reinterpret_cast<const char*>(begin), length);
    }
};

std::vector<std::byte> compressPayload(Codec codec, std::span<const std::byte> raw, std::string* error) {
    if (codec == Codec::None) return {raw.begin(), raw.end()};
#if defined(IRRCRY_LEVEL_HAVE_LZ4)
    if (codec == Codec::Lz4) {
        if (raw.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            if (error) *error = "LZ4 chunk exceeds the 2 GiB API limit";
            return {};
        }
        const int bound = LZ4_compressBound(static_cast<int>(raw.size()));
        std::vector<std::byte> out(static_cast<std::size_t>(bound));
        const int written = LZ4_compress_default(reinterpret_cast<const char*>(raw.data()),
                                                 reinterpret_cast<char*>(out.data()),
                                                 static_cast<int>(raw.size()), bound);
        if (written <= 0) {
            if (error) *error = "LZ4 compression failed";
            return {};
        }
        out.resize(static_cast<std::size_t>(written));
        return out;
    }
#endif
#if defined(IRRCRY_LEVEL_HAVE_ZSTD)
    if (codec == Codec::Zstd) {
        std::vector<std::byte> out(ZSTD_compressBound(raw.size()));
        const auto written = ZSTD_compress(out.data(), out.size(), raw.data(), raw.size(), 3);
        if (ZSTD_isError(written)) {
            if (error) *error = std::string("Zstd compression failed: ") + ZSTD_getErrorName(written);
            return {};
        }
        out.resize(written);
        return out;
    }
#endif
    if (error) *error = "requested .elbin codec is not available in this build";
    return {};
}

// Decompressed chunks never legitimately approach this size; a larger value in a
// corrupted/hostile chunk directory must be rejected instead of attempting a
// multi-GiB allocation before the payload CRC is even checked.
constexpr std::uint64_t MaxDecompressedChunkBytes = 512ull * 1024ull * 1024ull;

std::vector<std::byte> decompressPayload(Codec codec, std::span<const std::byte> stored,
                                         std::uint32_t rawSize, std::string* error) {
    if (codec == Codec::None) return {stored.begin(), stored.end()};
    if (rawSize > MaxDecompressedChunkBytes) {
        if (error) *error = ".elbin chunk expands beyond the supported size limit";
        return {};
    }
#if defined(IRRCRY_LEVEL_HAVE_LZ4)
    if (codec == Codec::Lz4) {
        // Hard property of the LZ4 block format: stored bytes cannot decode to
        // more than ~255x their own size; larger rawSize values are corruption.
        const std::uint64_t expansionBound = static_cast<std::uint64_t>(stored.size()) * 255ull + 16ull;
        if (rawSize > expansionBound) {
            if (error) *error = ".elbin chunk expands beyond the LZ4 block-format ratio";
            return {};
        }
        std::vector<std::byte> out(rawSize);
        const int decoded = LZ4_decompress_safe(reinterpret_cast<const char*>(stored.data()),
                                                reinterpret_cast<char*>(out.data()),
                                                static_cast<int>(stored.size()), static_cast<int>(rawSize));
        if (decoded < 0 || static_cast<std::uint32_t>(decoded) != rawSize) {
            if (error) *error = "LZ4 decompression failed";
            return {};
        }
        return out;
    }
#endif
#if defined(IRRCRY_LEVEL_HAVE_ZSTD)
    if (codec == Codec::Zstd) {
        // Single-shot Zstd frames declare their content size; a mismatching
        // directory rawSize is corruption (the CRC would have rejected it later,
        // but not before the allocation).
        const auto declared = ZSTD_getFrameContentSize(stored.data(), stored.size());
        if (declared == ZSTD_CONTENTSIZE_ERROR) {
            if (error) *error = ".elbin chunk is not a Zstd frame";
            return {};
        }
        if (declared != ZSTD_CONTENTSIZE_UNKNOWN && declared != static_cast<std::uint64_t>(rawSize)) {
            if (error) *error = ".elbin chunk size does not match the Zstd frame header";
            return {};
        }
        std::vector<std::byte> out(rawSize);
        const auto decoded = ZSTD_decompress(out.data(), out.size(), stored.data(), stored.size());
        if (ZSTD_isError(decoded) || decoded != rawSize) {
            if (error) *error = std::string("Zstd decompression failed: ") + ZSTD_getErrorName(decoded);
            return {};
        }
        return out;
    }
#endif
    if (error) *error = ".elbin chunk uses a codec that is not available in this build";
    return {};
}

// Record body plus a trailing string table; offsets are payload-relative.
struct ChunkBuilder final {
    ByteWriter body;
    ByteWriter table;
    std::uint32_t addString(const std::string& text) {
        const auto offset = static_cast<std::uint32_t>(table.bytes.size());
        table.raw({reinterpret_cast<const std::byte*>(text.data()), text.size()});
        return offset;
    }
    std::vector<std::byte> finish(std::uint32_t alignment) {
        body.raw(table.bytes);
        body.padTo(alignment);
        return std::move(body.bytes);
    }
};

void encodeValue16(ByteWriter& w, const scripting::ScriptValue& value) {
    std::array<std::byte, 16> slot{};
    auto putU32 = [&](std::size_t at, std::uint32_t bits) {
        for (unsigned i = 0; i < 4; ++i) slot[at + i] = static_cast<std::byte>((bits >> (i * 8)) & 0xff);
    };
    auto putF = [&](std::size_t at, float v) { std::uint32_t bits = 0; std::memcpy(&bits, &v, 4); putU32(at, bits); };
    auto putU64 = [&](std::size_t at, std::uint64_t v) {
        for (unsigned i = 0; i < 8; ++i) slot[at + i] = static_cast<std::byte>((v >> (i * 8)) & 0xff);
    };
    switch (value.type) {
        case scripting::ScriptPropertyType::Float: putF(0, value.floatValue); break;
        case scripting::ScriptPropertyType::Int:
        case scripting::ScriptPropertyType::EntityGuid: putU64(0, static_cast<std::uint64_t>(value.intValue)); break;
        case scripting::ScriptPropertyType::Bool: slot[0] = static_cast<std::byte>(value.boolValue ? 1 : 0); break;
        case scripting::ScriptPropertyType::Vec2: putF(0, value.vec2Value.x); putF(4, value.vec2Value.y); break;
        case scripting::ScriptPropertyType::Vec3:
            putF(0, value.vec3Value.x); putF(4, value.vec3Value.y); putF(8, value.vec3Value.z);
            break;
        case scripting::ScriptPropertyType::AssetGuid:
            std::memcpy(slot.data(), value.guidValue.bytes.data(), 16);
            break;
    }
    w.raw(slot);
}

scripting::ScriptValue decodeValue16(const std::byte* slot, std::uint8_t type) {
    using scripting::ScriptPropertyType;
    auto getU32 = [&](std::size_t i) {
        return static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i])) |
            (static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i + 1])) << 8) |
            (static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i + 2])) << 16) |
            (static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i + 3])) << 24);
    };
    auto getF = [&](std::size_t i) { const auto bits = getU32(i); float v = 0.0f; std::memcpy(&v, &bits, 4); return v; };
    auto getU64 = [&](std::size_t i) {
        std::uint64_t v = 0;
        for (unsigned k = 0; k < 8; ++k) v |= static_cast<std::uint64_t>(static_cast<unsigned char>(slot[i + k])) << (k * 8);
        return v;
    };
    switch (static_cast<ScriptPropertyType>(type)) {
        case ScriptPropertyType::Float: return scripting::ScriptValue::makeFloat(getF(0));
        case ScriptPropertyType::Int: return scripting::ScriptValue::makeInt(static_cast<std::int64_t>(getU64(0)));
        case ScriptPropertyType::Bool: return scripting::ScriptValue::makeBool(slot[0] != std::byte{0});
        case ScriptPropertyType::Vec2: return scripting::ScriptValue::makeVec2({getF(0), getF(4)});
        case ScriptPropertyType::Vec3: return scripting::ScriptValue::makeVec3({getF(0), getF(4), getF(8)});
        case ScriptPropertyType::EntityGuid: {
            scripting::ScriptValue v;
            v.type = ScriptPropertyType::EntityGuid;
            v.intValue = static_cast<std::int64_t>(getU64(0));
            return v;
        }
        case ScriptPropertyType::AssetGuid: {
            scripting::ScriptValue v;
            v.type = ScriptPropertyType::AssetGuid;
            std::memcpy(v.guidValue.bytes.data(), slot, 16);
            return v;
        }
    }
    return scripting::ScriptValue::makeBool(false);
}

struct RawChunk final {
    std::string id;
    std::vector<std::byte> raw;
};

[[nodiscard]] std::vector<RawChunk> buildChunks(const LevelDocument& document) {
    using scripting::ScriptComponentData;
    std::vector<RawChunk> chunks;

    { // META (48-byte record, name in the string table)
        ChunkBuilder b;
        const std::uint32_t nameOfs = b.addString(document.name);
        b.body.u32(nameOfs);
        b.body.u32(static_cast<std::uint32_t>(document.name.size()));
        b.body.u8(static_cast<std::uint8_t>(document.mode));
        b.body.u8(static_cast<std::uint8_t>(document.sectorSize));
        b.body.u8(0);
        b.body.u8(0);
        b.body.guid(document.levelGuid);
        b.body.u64(document.entities.size());
        b.body.u64(0);
        b.body.u32(0); // pad to 48
        chunks.push_back({"META", b.finish(16)});
    }

    { // ENTT (80-byte records)
        ChunkBuilder b;
        b.body.u32(static_cast<std::uint32_t>(document.entities.size()));
        for (const auto& entity : document.entities) {
            const std::uint32_t nameOfs = b.addString(entity.name);
            const std::uint32_t sortingOfs = b.addString(entity.sortingLayer);
            b.body.u64(entity.id);
            b.body.u64(entity.layerId);
            b.body.u32(entity.kind);
            b.body.u32((entity.visible ? 1u : 0u) | (entity.ySort ? 2u : 0u));
            b.body.f32(entity.transform.position.x); b.body.f32(entity.transform.position.y); b.body.f32(entity.transform.position.z);
            b.body.f32(entity.transform.rotationEulerDeg.x); b.body.f32(entity.transform.rotationEulerDeg.y); b.body.f32(entity.transform.rotationEulerDeg.z);
            b.body.f32(entity.transform.scale.x); b.body.f32(entity.transform.scale.y); b.body.f32(entity.transform.scale.z);
            b.body.u32(nameOfs);
            b.body.u32(static_cast<std::uint32_t>(entity.name.size()));
            b.body.u32(static_cast<std::uint32_t>(entity.orderInLayer));
            b.body.u32(sortingOfs);
            b.body.u32(static_cast<std::uint32_t>(entity.sortingLayer.size()));
            // 8 + 8 + 4 + 4 + 36 + 4*5 = 80
        }
        chunks.push_back({"ENTT", b.finish(16)});
    }

    { // COMP (32-byte records + 32-byte param entries; strings in the table)
        ChunkBuilder b;
        struct PendingParam { std::uint32_t nameOfs; std::string name; ComponentParamValue value; };
        struct PendingComponent { std::uint64_t owner; std::uint32_t kind; std::uint32_t enabled; std::vector<PendingParam> params; };
        std::vector<PendingComponent> pending;
        for (const auto& entity : document.entities)
            for (const auto& component : entity.components) {
                PendingComponent next;
                next.owner = entity.id;
                next.kind = component.componentKind;
                next.enabled = component.enabled ? 1u : 0u;
                for (const auto& [name, value] : component.params)
                    next.params.push_back({0, name, value});
                pending.push_back(std::move(next));
            }
        b.body.u32(static_cast<std::uint32_t>(pending.size()));
        for (auto& component : pending) {
            b.body.u64(component.owner);
            b.body.u32(component.kind);
            b.body.u32(component.enabled);
            b.body.u32(static_cast<std::uint32_t>(component.params.size()));
            b.body.u32(0);
            b.body.u32(0);
            b.body.u32(0); // 32-byte record
        }
        for (auto& component : pending)
            for (auto& param : component.params) {
                // Param names and String-kind values both live in the chunk string table.
                param.nameOfs = b.addString(param.name);
                b.body.u32(param.nameOfs);
                b.body.u32(static_cast<std::uint32_t>(param.name.size()));
                std::uint32_t valueTableOfs = 0;
                if (param.value.kind == ComponentParamValue::Kind::String)
                    valueTableOfs = b.addString(param.value.textValue);
                b.body.u8(static_cast<std::uint8_t>(param.value.kind));
                b.body.u8(0); b.body.u8(0); b.body.u8(0);
                ByteWriter slot;
                switch (param.value.kind) {
                    case ComponentParamValue::Kind::Int: {
                        const auto v = static_cast<std::uint64_t>(param.value.intValue);
                        for (unsigned k = 0; k < 8; ++k) slot.bytes.push_back(static_cast<std::byte>((v >> (k * 8)) & 0xff));
                        break;
                    }
                    case ComponentParamValue::Kind::Float: {
                        std::uint32_t bits = 0; std::memcpy(&bits, &param.value.floatValue, 4);
                        for (unsigned k = 0; k < 4; ++k) slot.bytes.push_back(static_cast<std::byte>((bits >> (k * 8)) & 0xff));
                        break;
                    }
                    case ComponentParamValue::Kind::Bool:
                        slot.bytes.push_back(static_cast<std::byte>(param.value.boolValue ? 1 : 0));
                        break;
                    case ComponentParamValue::Kind::Vec3: {
                        const float v[3] = {param.value.vec3Value.x, param.value.vec3Value.y, param.value.vec3Value.z};
                        for (unsigned c = 0; c < 3; ++c) {
                            std::uint32_t bits = 0; std::memcpy(&bits, &v[c], 4);
                            for (unsigned k = 0; k < 4; ++k) slot.bytes.push_back(static_cast<std::byte>((bits >> (k * 8)) & 0xff));
                        }
                        break;
                    }
                    case ComponentParamValue::Kind::String: {
                        const auto len = static_cast<std::uint32_t>(param.value.textValue.size());
                        for (unsigned k = 0; k < 4; ++k) slot.bytes.push_back(static_cast<std::byte>((valueTableOfs >> (k * 8)) & 0xff));
                        for (unsigned k = 0; k < 4; ++k) slot.bytes.push_back(static_cast<std::byte>((len >> (k * 8)) & 0xff));
                        break;
                    }
                    case ComponentParamValue::Kind::Guid:
                        slot.raw({reinterpret_cast<const std::byte*>(param.value.guidValue.bytes.data()), 16});
                        break;
                }
                slot.bytes.resize(16, std::byte{0});
                b.body.raw(slot.bytes);
                b.body.u32(0); // 12 + 16 + 4 = 32
            }
        chunks.push_back({"COMP", b.finish(16)});
    }

    { // PREF (48-byte records + 48-byte override entries)
        ChunkBuilder b;
        std::vector<const LevelEntity*> prefabEntities;
        for (const auto& entity : document.entities)
            if (!entity.prefabGuid.isZero()) prefabEntities.push_back(&entity);
        b.body.u32(static_cast<std::uint32_t>(prefabEntities.size()));
        for (const auto* entity : prefabEntities) {
            b.body.u64(entity->id);
            b.body.guid(entity->prefabGuid);
            b.body.u64(entity->prefabParentId);
            b.body.u32(static_cast<std::uint32_t>(entity->prefabOverrides.size()));
            b.body.u32(0);
            b.body.u32(0);
            b.body.u32(0); // 8 + 16 + 8 + 4 + 12 = 48
        }
        for (const auto* entity : prefabEntities)
            for (const auto& [name, value] : entity->prefabOverrides) {
                b.body.u64(entity->id);
                b.body.u32(b.addString(name));
                b.body.u32(static_cast<std::uint32_t>(name.size()));
                b.body.u8(static_cast<std::uint8_t>(value.type));
                b.body.u8(0); b.body.u8(0); b.body.u8(0);
                encodeValue16(b.body, value);
                b.body.u32(0); b.body.u32(0); b.body.u32(0); // 8 + 4 + 4 + 4 + 16 + 12 = 48
            }
        chunks.push_back({"PREF", b.finish(16)});
    }

    { // GRID (32-byte headers + 8-byte cells)
        ChunkBuilder b;
        b.body.u32(static_cast<std::uint32_t>(document.tilemaps.size()));
        for (const auto& tilemap : document.tilemaps) {
            const std::uint32_t nameOfs = b.addString(tilemap.name);
            b.body.u32(nameOfs);
            b.body.u32(static_cast<std::uint32_t>(tilemap.name.size()));
            b.body.u32(tilemap.cellSizePx);
            b.body.u32(tilemap.width);
            b.body.u32(tilemap.height);
            b.body.u32(0);
            b.body.u32(0);
            b.body.u32(0); // 8 * u32 = 32
        }
        for (const auto& tilemap : document.tilemaps) {
            b.body.padTo(8);
            for (const auto& cell : tilemap.cells) {
                b.body.u32(static_cast<std::uint32_t>(cell.tileId));
                b.body.u8(cell.bitmask);
                b.body.u8(cell.flags);
                b.body.u16(0);
            }
        }
        chunks.push_back({"GRID", b.finish(16)});
    }

    { // STRD (16-byte records)
        ByteWriter b;
        b.u32(static_cast<std::uint32_t>(document.entities.size()));
        for (const auto& entity : document.entities) {
            b.u64(entity.id);
            b.u8(entity.strideHint);
            b.u8(0);
            b.u16(0);
            b.u32(0);
        }
        b.padTo(16);
        chunks.push_back({"STRD", std::move(b.bytes)});
    }

    { // SCRP (class table + property-name table + instances + aligned blobs)
        ChunkBuilder b;
        std::vector<assetfmt::Guid> classOrder;
        std::vector<std::string> classNames;
        std::vector<std::string> propertyNames;
        struct ScriptRow {
            std::uint64_t entityId;
            std::uint32_t classIndex;
            const ScriptComponentData* script;
            std::vector<std::uint32_t> propertyIds;
        };
        std::vector<ScriptRow> rows;
        auto classIndex = [&](const assetfmt::Guid& guid, const std::string& fallbackName) {
            const auto it = std::find(classOrder.begin(), classOrder.end(), guid);
            if (it != classOrder.end()) return static_cast<std::uint32_t>(it - classOrder.begin());
            classOrder.push_back(guid);
            classNames.push_back(fallbackName);
            return static_cast<std::uint32_t>(classOrder.size() - 1);
        };
        auto propertyId = [&](const std::string& name) {
            const auto it = std::find(propertyNames.begin(), propertyNames.end(), name);
            if (it != propertyNames.end()) return static_cast<std::uint32_t>(it - propertyNames.begin());
            propertyNames.push_back(name);
            return static_cast<std::uint32_t>(propertyNames.size() - 1);
        };
        for (const auto& entity : document.entities) {
            if (entity.script.classGuid.isZero()) continue;
            ScriptRow row;
            row.entityId = entity.id;
            row.script = &entity.script;
            row.classIndex = classIndex(entity.script.classGuid, entity.script.classGuid.toString());
            for (const auto& [name, value] : entity.script.properties)
                row.propertyIds.push_back(propertyId(name));
            rows.push_back(std::move(row));
        }
        b.body.u32(static_cast<std::uint32_t>(classOrder.size()));
        b.body.u32(static_cast<std::uint32_t>(propertyNames.size()));
        b.body.u32(static_cast<std::uint32_t>(rows.size()));
        b.body.u32(0);
        std::vector<std::uint32_t> classNameOfs;
        for (auto& name : classNames) classNameOfs.push_back(b.addString(name));
        std::vector<std::uint32_t> instancesPerClass(classOrder.size(), 0);
        // Distinct SerializeField names referenced by each class's instances: the
        // count the SCRP field-count column actually means (registry field counts are
        // not known at cook time without a registry).
        std::vector<std::uint32_t> fieldsPerClass(classOrder.size(), 0);
        {
            std::vector<std::vector<std::uint32_t>> seen(classOrder.size());
            for (const auto& row : rows) {
                ++instancesPerClass[row.classIndex];
                for (std::size_t p = 0; p < row.script->properties.size(); ++p)
                    if (std::find(seen[row.classIndex].begin(), seen[row.classIndex].end(),
                                  row.propertyIds[p]) == seen[row.classIndex].end())
                        seen[row.classIndex].push_back(row.propertyIds[p]);
            }
            for (std::size_t i = 0; i < classOrder.size(); ++i) fieldsPerClass[i] = static_cast<std::uint32_t>(seen[i].size());
        }
        for (std::size_t i = 0; i < classOrder.size(); ++i) {
            b.body.guid(classOrder[i]);
            b.body.u32(classNameOfs[i]);
            b.body.u32(static_cast<std::uint32_t>(classNames[i].size()));
            b.body.u32(instancesPerClass[i]);
            b.body.u32(fieldsPerClass[i]); // 16 + 4*4 = 32
        }
        for (auto& name : propertyNames) {
            b.body.u32(b.addString(name));
            b.body.u32(static_cast<std::uint32_t>(name.size()));
        }
        for (const auto& row : rows) {
            b.body.u64(row.entityId);
            b.body.u32(row.classIndex);
            b.body.u32(static_cast<std::uint32_t>(row.script->properties.size()));
            b.body.u8(static_cast<std::uint8_t>(row.script->backend));
            b.body.u8(row.script->strideHint);
            b.body.u16(0);
            b.body.u32(0); // blobOfs (patched below)
            b.body.u32(0); // blobBytes (patched below)
            b.body.u32(0); // pad → 32
        }
        for (std::size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex) {
            const auto& row = rows[rowIndex];
            b.body.padTo(16); // property blobs are 16-byte aligned within the payload
            const auto blobOfs = static_cast<std::uint32_t>(b.body.bytes.size());
            for (std::size_t p = 0; p < row.script->properties.size(); ++p) {
                b.body.u8(static_cast<std::uint8_t>(row.script->properties[p].second.type));
                b.body.u8(0); b.body.u8(0); b.body.u8(0);
                b.body.u32(row.propertyIds[p]);
                encodeValue16(b.body, row.script->properties[p].second);
                b.body.u32(0); b.body.u32(0); // 8 + 16 + 8 = 32
            }
            const auto instanceAreaBegin = 16 + classOrder.size() * ScrpClassBytes +
                                           propertyNames.size() * ScrpPropertyBytes;
            const std::size_t entry = instanceAreaBegin + rowIndex * ScrpInstanceBytes;
            // Instance entry layout: entityId(8) classIndex(4) propertyCount(4)
            // backend(1) strideHint(1) pad(2) blobOfs(4)@20 blobBytes(4)@24 pad(4).
            b.body.patchU32(entry + 20, blobOfs);
            b.body.patchU32(entry + 24, static_cast<std::uint32_t>(row.script->properties.size() * ScrpBlobEntryBytes));
        }
        chunks.push_back({"SCRP", b.finish(16)});
    }

    { // LAYR (32-byte records)
        if (!document.layers.empty()) {
            ChunkBuilder b;
            b.body.u32(static_cast<std::uint32_t>(document.layers.size()));
            for (const auto& layer : document.layers) {
                const std::uint32_t nameOfs = b.addString(layer.name);
                b.body.u64(layer.id);
                b.body.u32(nameOfs);
                b.body.u32(static_cast<std::uint32_t>(layer.name.size()));
                b.body.u32(layer.visible ? 1u : 0u);
                b.body.u32(layer.frozen ? 1u : 0u);
                b.body.u32(0); b.body.u32(0); // pad to 32
            }
            chunks.push_back({"LAYR", b.finish(16)});
        }
    }

    { // ENTE (32-byte records: parent linkage + source asset path)
        std::vector<const LevelEntity*> extended;
        for (const auto& entity : document.entities)
            if (entity.parentId != 0 || !entity.assetPath.empty() || entity.material)
                extended.push_back(&entity);
        if (!extended.empty()) {
            ChunkBuilder b;
            b.body.u32(static_cast<std::uint32_t>(extended.size()));
            for (const auto* entity : extended) {
                const std::uint32_t assetOfs = b.addString(entity->assetPath);
                b.body.u64(entity->id);
                b.body.u64(entity->parentId);
                b.body.u32(assetOfs);
                b.body.u32(static_cast<std::uint32_t>(entity->assetPath.size()));
                b.body.u32(entity->material ? 1u : 0u);
                b.body.u32(0); // pad to 32
            }
            chunks.push_back({"ENTE", b.finish(16)});
        }
    }

    { // MATR (112-byte records: full material assignment)
        std::vector<const LevelEntity*> withMaterial;
        for (const auto& entity : document.entities)
            if (entity.material) withMaterial.push_back(&entity);
        if (!withMaterial.empty()) {
            ChunkBuilder b;
            b.body.u32(static_cast<std::uint32_t>(withMaterial.size()));
            for (const auto* entity : withMaterial) {
                const auto& m = *entity->material;
                std::uint32_t texOfs[4];
                for (unsigned i = 0; i < 4; ++i) texOfs[i] = b.addString(m.textureLayers[i]);
                b.body.u64(entity->id);
                for (unsigned i = 0; i < 4; ++i) {
                    b.body.u32(texOfs[i]);
                    b.body.u32(static_cast<std::uint32_t>(m.textureLayers[i].size()));
                }
                b.body.f32(static_cast<float>(m.diffuseR)); b.body.f32(static_cast<float>(m.diffuseG));
                b.body.f32(static_cast<float>(m.diffuseB)); b.body.f32(static_cast<float>(m.diffuseA));
                b.body.f32(static_cast<float>(m.ambientR)); b.body.f32(static_cast<float>(m.ambientG));
                b.body.f32(static_cast<float>(m.ambientB));
                b.body.f32(static_cast<float>(m.specularR)); b.body.f32(static_cast<float>(m.specularG));
                b.body.f32(static_cast<float>(m.specularB));
                b.body.f32(static_cast<float>(m.emissiveR)); b.body.f32(static_cast<float>(m.emissiveG));
                b.body.f32(static_cast<float>(m.emissiveB));
                b.body.f32(m.shininess);
                std::uint32_t flags = 0;
                if (m.wireframe) flags |= 1u;
                if (m.lighting) flags |= 2u;
                if (m.backfaceCulling) flags |= 4u;
                if (m.transparent) flags |= 8u;
                b.body.u32(flags);
                b.body.u32(0); b.body.u32(0); b.body.u32(0); // pad to 112
            }
            chunks.push_back({"MATR", b.finish(16)});
        }
    }

    { // R2DS (single 32-byte record)
        if (!document.tilemaps.empty() || document.mode != LevelMode::ThreeD) {
            const auto& rs = document.renderSettings2D;
            ByteWriter b;
            b.u32(rs.pixelsPerUnit);
            b.f32(rs.cameraWidth);
            b.f32(rs.cameraHeight);
            b.f32(static_cast<float>(rs.ambientR)); b.f32(static_cast<float>(rs.ambientG)); b.f32(static_cast<float>(rs.ambientB));
            b.u32(rs.ySortGlobal ? 1u : 0u);
            b.u32(0); // pad to 32
            chunks.push_back({"R2DS", std::move(b.bytes)});
        }
    }

    { // SUBL (32-byte records)
        if (!document.subLevels.empty()) {
            ChunkBuilder b;
            b.body.u32(static_cast<std::uint32_t>(document.subLevels.size()));
            for (const auto& sub : document.subLevels) {
                const std::uint32_t pathOfs = b.addString(sub.path);
                b.body.u32(pathOfs);
                b.body.u32(static_cast<std::uint32_t>(sub.path.size()));
                b.body.u32(sub.enabled ? 1u : 0u);
                b.body.f32(sub.offset.x); b.body.f32(sub.offset.y); b.body.f32(sub.offset.z);
                b.body.u32(0); b.body.u32(0); // pad to 32
            }
            chunks.push_back({"SUBL", b.finish(16)});
        }
    }

    { // EVNT (event headers + pages + conditions + commands)
        if (!document.events.empty()) {
            ChunkBuilder b;
            struct PendingEvent { const events::LevelEvent* event; std::uint32_t nameOfs; };
            std::vector<PendingEvent> pending;
            for (const auto& event : document.events)
                pending.push_back({&event, 0});
            b.body.u32(static_cast<std::uint32_t>(pending.size()));
            for (auto& entry : pending) {
                entry.nameOfs = b.addString(entry.event->name);
                b.body.u64(entry.event->id);
                b.body.u64(entry.event->entityId);
                b.body.u8(static_cast<std::uint8_t>(entry.event->trigger));
                b.body.u8(entry.event->enabled ? 1u : 0u);
                b.body.u16(static_cast<std::uint16_t>(entry.event->pages.size()));
                b.body.u32(entry.nameOfs);
                b.body.u32(static_cast<std::uint32_t>(entry.event->name.size()));
                b.body.u32(0); // pad to 32
            }
            for (auto& entry : pending) {
                for (const auto& page : entry.event->pages) {
                    b.body.u16(static_cast<std::uint16_t>(page.conditions.size()));
                    b.body.u16(static_cast<std::uint16_t>(page.commands.size()));
                    b.body.u8(page.parallel ? 1u : 0u);
                    b.body.u8(page.autorun ? 1u : 0u);
                    b.body.u32(0); b.body.u32(0); b.body.u32(0); // pad to 16
                }
            }
            for (auto& entry : pending) {
                for (const auto& page : entry.event->pages)
                    for (const auto& cond : page.conditions) {
                        const std::uint32_t keyOfs = b.addString(cond.key);
                        const std::uint32_t textOfs = b.addString(cond.text);
                        b.body.u32(keyOfs);
                        b.body.u32(static_cast<std::uint32_t>(cond.key.size()));
                        b.body.u8(static_cast<std::uint8_t>(cond.op));
                        b.body.u8(0); b.body.u8(0); b.body.u8(0);
                        b.body.f64(cond.value);
                        b.body.u32(textOfs);
                        b.body.u32(static_cast<std::uint32_t>(cond.text.size()));
                        b.body.u32(0); // pad to 32
                    }
            }
            for (auto& entry : pending) {
                for (const auto& page : entry.event->pages)
                    for (const auto& cmd : page.commands) {
                        const std::uint32_t targetOfs = b.addString(cmd.target);
                        const std::uint32_t nameOfs = b.addString(cmd.name);
                        const std::uint32_t textOfs = b.addString(cmd.text);
                        b.body.u8(static_cast<std::uint8_t>(cmd.type));
                        b.body.u8(0); b.body.u8(0); b.body.u8(0);
                        b.body.u32(targetOfs);
                        b.body.u32(static_cast<std::uint32_t>(cmd.target.size()));
                        b.body.u32(nameOfs);
                        b.body.u32(static_cast<std::uint32_t>(cmd.name.size()));
                        b.body.f64(cmd.x); b.body.f64(cmd.y); b.body.f64(cmd.z); b.body.f64(cmd.value);
                        b.body.u32(textOfs);
                        b.body.u32(static_cast<std::uint32_t>(cmd.text.size()));
                        b.body.u32(0); b.body.u32(0); // pad to 64
                    }
            }
            chunks.push_back({"EVNT", b.finish(16)});
        }
    }

    return chunks;
}

} // namespace

bool codecAvailable(Codec codec) noexcept {
    switch (codec) {
        case Codec::None: return true;
        case Codec::Lz4:
#if defined(IRRCRY_LEVEL_HAVE_LZ4)
            return true;
#else
            return false;
#endif
        case Codec::Zstd:
#if defined(IRRCRY_LEVEL_HAVE_ZSTD)
            return true;
#else
            return false;
#endif
    }
    return false;
}

std::uint32_t crc32(const std::byte* data, std::size_t size) noexcept {
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= static_cast<std::uint8_t>(data[i]);
        for (unsigned k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ (0xedb88320u & static_cast<std::uint32_t>(-static_cast<std::int32_t>(crc & 1u)));
    }
    return ~crc;
}

bool cook(const LevelDocument& document, const CookOptions& options, std::vector<std::byte>& out,
          std::string* error) {
    if (options.chunkAlignment != 16 && options.chunkAlignment != 32) {
        if (error) *error = "chunk alignment must be 16 or 32";
        return false;
    }
    out.clear();
    try {
        const auto rawChunks = buildChunks(document);
        if (rawChunks.size() > 64) {
            if (error) *error = "too many chunks";
            return false;
        }
        struct Staged {
            const RawChunk* raw;
            std::vector<std::byte> stored;
            std::uint32_t rawCrc{};
        };
        std::vector<Staged> staged;
        staged.reserve(rawChunks.size());
        bool anyCompressed = false;
        for (const auto& chunk : rawChunks) {
            Staged s;
            s.raw = &chunk;
            s.rawCrc = crc32(chunk.raw.data(), chunk.raw.size());
            s.stored = compressPayload(options.codec, chunk.raw, error);
            if (options.codec != Codec::None && s.stored.empty() && !chunk.raw.empty()) return false;
            if (options.codec != Codec::None && !s.stored.empty()) anyCompressed = true;
            staged.push_back(std::move(s));
        }

        const std::uint32_t flags = (anyCompressed ? 1u : 0u) | (options.chunkAlignment == 32 ? 2u : 0u);
        ByteWriter file;
        // Header (64 bytes) — CRC and total size are patched after the payloads.
        file.raw({reinterpret_cast<const std::byte*>(Magic), sizeof(Magic)});
        file.u32(FormatVersion);
        file.u32(flags);
        file.u32(static_cast<std::uint32_t>(staged.size()));
        file.u32(0);
        file.u64(0);
        file.zero(32);
        // Chunk directory (offsets patched after the payloads are laid out).
        for (std::size_t i = 0; i < staged.size(); ++i) {
            const auto& id = staged[i].raw->id;
            for (unsigned k = 0; k < 4; ++k)
                file.bytes.push_back(static_cast<std::byte>(k < id.size() ? static_cast<unsigned char>(id[k]) : ' '));
            file.u32(options.codec == Codec::None ? static_cast<std::uint32_t>(Codec::None)
                                                  : static_cast<std::uint32_t>(options.codec));
            file.u32(0); // offset (patched)
            file.u32(0); // storedSize (patched)
            file.u32(static_cast<std::uint32_t>(staged[i].raw->raw.size()));
            file.u32(staged[i].rawCrc);
            file.u32(0);
            file.u32(0);
        }
        std::vector<std::uint64_t> offsets;
        for (const auto& s : staged) {
            const auto offset = [&] {
                const auto remainder = file.bytes.size() % options.chunkAlignment;
                return remainder == 0 ? file.bytes.size() : file.bytes.size() + options.chunkAlignment - remainder;
            }();
            while (file.bytes.size() < offset) file.bytes.push_back(std::byte{0});
            offsets.push_back(offset);
            file.raw(s.stored);
        }
        // Patch the directory.
        for (std::size_t i = 0; i < staged.size(); ++i) {
            const std::size_t entry = HeaderBytes + i * ChunkEntryBytes;
            file.patchU32(entry + 8, static_cast<std::uint32_t>(offsets[i]));
            file.patchU32(entry + 12, static_cast<std::uint32_t>(staged[i].stored.size()));
        }
        // Patch total size and header CRC (computed with the CRC field zeroed).
        const auto totalSize = static_cast<std::uint64_t>(file.bytes.size());
        for (unsigned k = 0; k < 8; ++k)
            file.bytes[24 + k] = static_cast<std::byte>((totalSize >> (k * 8)) & 0xff);
        const auto headerCrc = [&] {
            std::vector<std::byte> headerCopy(file.bytes.begin(), file.bytes.begin() + HeaderBytes);
            for (unsigned k = 0; k < 4; ++k) headerCopy[20 + k] = std::byte{0};
            return crc32(headerCopy.data(), headerCopy.size());
        }();
        for (unsigned k = 0; k < 4; ++k)
            file.bytes[20 + k] = static_cast<std::byte>((headerCrc >> (k * 8)) & 0xff);
        out = std::move(file.bytes);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

bool inspect(std::span<const std::byte> bytes, InspectResult& out, std::string* error) {
    try {
        if (bytes.size() < HeaderBytes) throw std::runtime_error("file is smaller than the .elbin header");
        ByteReader r(bytes.subspan(0, HeaderBytes));
        const auto magic = r.take(8);
        if (std::memcmp(magic.data(), Magic, 8) != 0) throw std::runtime_error("bad .elbin magic");
        out.version = r.u32();
        out.flags = r.u32();
        const auto chunkCount = r.u32();
        const auto headerCrc = r.u32();
        out.totalSize = r.u64();
        if (out.version != FormatVersion) throw std::runtime_error("unsupported .elbin version");
        if (out.totalSize != bytes.size()) throw std::runtime_error(".elbin total size mismatch");
        std::vector<std::byte> headerCopy(bytes.begin(), bytes.begin() + HeaderBytes);
        for (unsigned k = 0; k < 4; ++k) headerCopy[20 + k] = std::byte{0};
        out.headerCrcOk = crc32(headerCopy.data(), headerCopy.size()) == headerCrc;
        if (!out.headerCrcOk) throw std::runtime_error(".elbin header CRC mismatch");
        if (chunkCount > 64) throw std::runtime_error(".elbin chunk count out of range");
        const auto alignment = (out.flags & 2u) != 0u ? 32u : 16u;
        out.chunks.clear();
        ByteReader directory(bytes.subspan(HeaderBytes,
            std::min<std::size_t>(static_cast<std::size_t>(chunkCount) * ChunkEntryBytes, bytes.size() - HeaderBytes)));
        for (std::uint32_t i = 0; i < chunkCount; ++i) {
            ChunkInfo info;
            char id[4] = {0, 0, 0, 0};
            const auto fourcc = directory.take(4);
            std::memcpy(id, fourcc.data(), 4);
            info.id.assign(id, id + 4);
            info.codec = static_cast<Codec>(directory.u32());
            info.offset = directory.u32();
            info.storedSize = directory.u32();
            info.rawSize = directory.u32();
            info.crc32 = directory.u32();
            (void)directory.u32();
            (void)directory.u32();
            if (info.offset % alignment != 0) throw std::runtime_error(".elbin chunk offset violates alignment");
            if (static_cast<std::uint64_t>(info.offset) + info.storedSize > out.totalSize)
                throw std::runtime_error(".elbin chunk exceeds file bounds");
            out.chunks.push_back(std::move(info));
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

bool parse(std::span<const std::byte> bytes, LevelDocument& out, std::string* error) {
    InspectResult header;
    if (!inspect(bytes, header, error)) return false;
    try {
        LevelDocument document;
        struct ChunkView {
            std::string id;
            std::span<const std::byte> payload;
            std::vector<std::byte> scratch;
        };
        std::vector<ChunkView> views;
        for (const auto& info : header.chunks) {
            if (static_cast<std::uint64_t>(info.offset) + info.storedSize > bytes.size())
                throw std::runtime_error(".elbin chunk exceeds file bounds");
            ChunkView view;
            view.id = info.id;
            const auto stored = bytes.subspan(info.offset, info.storedSize);
            if (info.codec == Codec::None) {
                view.payload = stored;
            } else {
                view.scratch = decompressPayload(info.codec, stored, info.rawSize, error);
                view.payload = {view.scratch.data(), view.scratch.size()};
            }
            if (view.payload.size() != info.rawSize)
                throw std::runtime_error(".elbin chunk decompressed to an unexpected size");
            if (crc32(view.payload.data(), view.payload.size()) != info.crc32)
                throw std::runtime_error(".elbin chunk CRC mismatch: " + info.id);
            views.push_back(std::move(view));
        }
        const auto findChunk = [&](const char* id) -> ChunkView* {
            for (auto& view : views) if (view.id == id) return &view;
            return nullptr;
        };

        std::unordered_map<std::uint64_t, std::size_t> entityIndex;

        if (const auto* meta = findChunk("META")) {
            ByteReader r(meta->payload);
            const auto nameOfs = r.u32();
            const auto nameLen = r.u32();
            const auto mode = r.u8();
            const auto sectorSize = r.u8();
            (void)r.u8(); (void)r.u8();
            document.levelGuid = r.readGuid();
            (void)r.u64(); (void)r.u64();
            if (mode > 2) throw std::runtime_error("META: unknown level mode");
            document.mode = static_cast<LevelMode>(mode);
            if (sectorSize != 64 && sectorSize != 128) throw std::runtime_error("META: invalid sector size");
            document.sectorSize = sectorSize;
            document.name = r.string(nameOfs, nameLen, MetaRecordBytes, meta->payload.size() - MetaRecordBytes);
        } else {
            throw std::runtime_error(".elbin is missing the META chunk");
        }

        if (const auto* entt = findChunk("ENTT")) {
            ByteReader r(entt->payload);
            const auto count = r.u32();
            const auto tableOffset = 4 + static_cast<std::size_t>(count) * EnttRecordBytes;
            if (entt->payload.size() < tableOffset) throw std::runtime_error("ENTT: truncated records");
            const auto tableSize = entt->payload.size() - tableOffset;
            document.entities.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                auto& entity = document.entities[i];
                entity.id = r.u64();
                entity.layerId = r.u64();
                entity.kind = r.u32();
                const auto flags = r.u32();
                entity.visible = (flags & 1u) != 0;
                entity.ySort = (flags & 2u) != 0;
                entity.transform.position = {r.f32(), r.f32(), r.f32()};
                entity.transform.rotationEulerDeg = {r.f32(), r.f32(), r.f32()};
                entity.transform.scale = {r.f32(), r.f32(), r.f32()};
                const auto nameOfs = r.u32(); const auto nameLen = r.u32();
                entity.orderInLayer = static_cast<std::int32_t>(r.u32());
                const auto sortingOfs = r.u32(); const auto sortingLen = r.u32();
                entity.name = r.string(nameOfs, nameLen, tableOffset, tableSize);
                entity.sortingLayer = r.string(sortingOfs, sortingLen, tableOffset, tableSize);
                entityIndex.emplace(entity.id, i);
            }
        }

        if (const auto* comp = findChunk("COMP")) {
            ByteReader records(comp->payload);
            const auto count = records.u32();
            const auto recordsEnd = 4 + static_cast<std::size_t>(count) * CompRecordBytes;
            if (comp->payload.size() < recordsEnd) throw std::runtime_error("COMP: truncated records");
            struct Rec { std::uint64_t owner; std::uint32_t kind; std::uint32_t enabled; std::uint32_t paramCount; };
            std::vector<Rec> recs;
            for (std::uint32_t i = 0; i < count; ++i) {
                Rec rec;
                rec.owner = records.u64();
                rec.kind = records.u32();
                rec.enabled = records.u32();
                rec.paramCount = records.u32();
                (void)records.u32(); (void)records.u32(); (void)records.u32();
                recs.push_back(rec);
            }
            std::size_t totalParams = 0;
            for (const auto& rec : recs) totalParams += rec.paramCount;
            const auto tableOffset = recordsEnd + totalParams * CompParamBytes;
            if (comp->payload.size() < tableOffset) throw std::runtime_error("COMP: truncated param entries");
            const auto tableSize = comp->payload.size() - tableOffset;
            std::size_t cursor = recordsEnd;
            for (const auto& rec : recs) {
                LevelComponent component;
                component.componentKind = static_cast<std::uint8_t>(rec.kind);
                component.enabled = rec.enabled != 0;
                ByteReader chunk(comp->payload); // string lookups are chunk-relative
                for (std::uint32_t p = 0; p < rec.paramCount; ++p) {
                    ByteReader pr(comp->payload.subspan(cursor, CompParamBytes));
                    cursor += CompParamBytes;
                    const auto nameOfs = pr.u32();
                    const auto nameLen = pr.u32();
                    const auto kind = pr.u8();
                    (void)pr.u8(); (void)pr.u8(); (void)pr.u8();
                    const auto slot = pr.take(16);
                    (void)pr.u32();
                    ComponentParamValue value;
                    value.kind = static_cast<ComponentParamValue::Kind>(kind);
                    auto getU32 = [&](std::size_t i) {
                        return static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i])) |
                            (static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i + 1])) << 8) |
                            (static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i + 2])) << 16) |
                            (static_cast<std::uint32_t>(static_cast<unsigned char>(slot[i + 3])) << 24);
                    };
                    switch (value.kind) {
                        case ComponentParamValue::Kind::Int: {
                            std::uint64_t v = 0;
                            for (unsigned k = 0; k < 8; ++k)
                                v |= static_cast<std::uint64_t>(static_cast<unsigned char>(slot[k])) << (k * 8);
                            value.intValue = static_cast<std::int64_t>(v);
                            break;
                        }
                        case ComponentParamValue::Kind::Float: {
                            const auto bits = getU32(0);
                            std::memcpy(&value.floatValue, &bits, 4);
                            break;
                        }
                        case ComponentParamValue::Kind::Bool:
                            value.boolValue = slot[0] != std::byte{0};
                            break;
                        case ComponentParamValue::Kind::Vec3: {
                            const auto bx = getU32(0), by = getU32(4), bz = getU32(8);
                            std::memcpy(&value.vec3Value.x, &bx, 4);
                            std::memcpy(&value.vec3Value.y, &by, 4);
                            std::memcpy(&value.vec3Value.z, &bz, 4);
                            break;
                        }
                        case ComponentParamValue::Kind::String:
                            value.textValue = chunk.string(getU32(0), getU32(4), tableOffset, tableSize);
                            break;
                        case ComponentParamValue::Kind::Guid:
                            std::memcpy(value.guidValue.bytes.data(), slot.data(), 16);
                            break;
                    }
                    component.params.emplace_back(chunk.string(nameOfs, nameLen, tableOffset, tableSize), value);
                }
                if (const auto entity = entityIndex.find(rec.owner); entity != entityIndex.end())
                    document.entities[entity->second].components.push_back(std::move(component));
            }
        }

        if (const auto* pref = findChunk("PREF")) {
            ByteReader records(pref->payload);
            const auto count = records.u32();
            const auto recordsEnd = 4 + static_cast<std::size_t>(count) * PrefRecordBytes;
            if (pref->payload.size() < recordsEnd) throw std::runtime_error("PREF: truncated records");
            struct Rec { std::uint64_t id; assetfmt::Guid guid; std::uint64_t parent; std::uint32_t overrideCount; };
            std::vector<Rec> recs;
            for (std::uint32_t i = 0; i < count; ++i) {
                Rec rec;
                rec.id = records.u64();
                rec.guid = records.readGuid();
                rec.parent = records.u64();
                rec.overrideCount = records.u32();
                (void)records.u32(); (void)records.u32(); (void)records.u32();
                recs.push_back(rec);
            }
            std::size_t totalOverrides = 0;
            for (const auto& rec : recs) totalOverrides += rec.overrideCount;
            const auto tableOffset = recordsEnd + totalOverrides * PrefOverrideBytes;
            if (pref->payload.size() < tableOffset) throw std::runtime_error("PREF: truncated override entries");
            const auto tableSize = pref->payload.size() - tableOffset;
            ByteReader prefChunk(pref->payload); // string lookups are chunk-relative
            std::size_t cursor = recordsEnd;
            for (const auto& rec : recs) {
                const auto entity = entityIndex.find(rec.id);
                if (entity == entityIndex.end()) { cursor += rec.overrideCount * PrefOverrideBytes; continue; }
                auto& target = document.entities[entity->second];
                target.prefabGuid = rec.guid;
                target.prefabParentId = rec.parent;
                for (std::uint32_t o = 0; o < rec.overrideCount; ++o) {
                    ByteReader orr(pref->payload.subspan(cursor, PrefOverrideBytes));
                    cursor += PrefOverrideBytes;
                    (void)orr.u64();
                    const auto nameOfs = orr.u32(); const auto nameLen = orr.u32();
                    const auto type = orr.u8();
                    (void)orr.u8(); (void)orr.u8(); (void)orr.u8();
                    const auto slot = orr.take(16);
                    (void)orr.u32(); (void)orr.u32(); (void)orr.u32();
                    target.prefabOverrides.emplace_back(prefChunk.string(nameOfs, nameLen, tableOffset, tableSize),
                                                        decodeValue16(slot.data(), type));
                }
            }
        }

        if (const auto* grid = findChunk("GRID")) {
            ByteReader r(grid->payload);
            const auto count = r.u32();
            if (grid->payload.size() < 4 + static_cast<std::size_t>(count) * GridHeaderBytes)
                throw std::runtime_error("GRID: truncated headers");
            struct MapHeader { std::uint32_t nameOfs, nameLen, cellSize, width, height; };
            std::vector<MapHeader> headers;
            for (std::uint32_t i = 0; i < count; ++i) {
                MapHeader h;
                h.nameOfs = r.u32(); h.nameLen = r.u32();
                h.cellSize = r.u32(); h.width = r.u32(); h.height = r.u32();
                (void)r.u32(); (void)r.u32(); (void)r.u32();
                headers.push_back(h);
            }
            std::size_t cellsBegin = 4 + static_cast<std::size_t>(count) * GridHeaderBytes;
            cellsBegin = (cellsBegin + 7) / 8 * 8;
            std::size_t totalCells = 0;
            for (const auto& h : headers) totalCells += static_cast<std::size_t>(h.width) * h.height;
            const auto tableOffset = cellsBegin + totalCells * 8;
            if (grid->payload.size() < tableOffset) throw std::runtime_error("GRID: truncated cells");
            const auto tableSize = grid->payload.size() - tableOffset;
            std::size_t cursor = cellsBegin;
            for (const auto& h : headers) {
                LevelTileMap tilemap;
                tilemap.name = r.string(h.nameOfs, h.nameLen, tableOffset, tableSize);
                tilemap.cellSizePx = h.cellSize;
                tilemap.width = h.width;
                tilemap.height = h.height;
                tilemap.cells.reserve(static_cast<std::size_t>(h.width) * h.height);
                for (std::uint32_t c = 0; c < h.width * h.height; ++c) {
                    ByteReader cr(grid->payload.subspan(cursor, 8));
                    cursor += 8;
                    LevelTileCell cell;
                    cell.tileId = static_cast<std::int32_t>(cr.u32());
                    cell.bitmask = cr.u8();
                    cell.flags = cr.u8();
                    (void)cr.u16();
                    tilemap.cells.push_back(cell);
                }
                document.tilemaps.push_back(std::move(tilemap));
            }
        }

        if (const auto* strd = findChunk("STRD")) {
            ByteReader r(strd->payload);
            const auto count = r.u32();
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto id = r.u64();
                const auto stride = r.u8();
                (void)r.u8(); (void)r.u16(); (void)r.u32();
                if (const auto entity = entityIndex.find(id); entity != entityIndex.end())
                    document.entities[entity->second].strideHint = stride;
            }
        }

        if (const auto* scrp = findChunk("SCRP")) {
            ByteReader r(scrp->payload);
            const auto classCount = r.u32();
            const auto propertyCount = r.u32();
            const auto instanceCount = r.u32();
            (void)r.u32();
            struct ClassRec { assetfmt::Guid guid; std::uint32_t nameOfs, nameLen; };
            std::vector<ClassRec> classes;
            for (std::uint32_t i = 0; i < classCount; ++i) {
                ClassRec rec;
                rec.guid = r.readGuid();
                rec.nameOfs = r.u32(); rec.nameLen = r.u32();
                (void)r.u32(); (void)r.u32();
                classes.push_back(rec);
            }
            std::vector<std::pair<std::uint32_t, std::uint32_t>> propertyNames;
            for (std::uint32_t i = 0; i < propertyCount; ++i)
                propertyNames.emplace_back(r.u32(), r.u32());
            struct InstanceRec {
                std::uint64_t entityId; std::uint32_t classIndex; std::uint32_t propertyCount;
                std::uint8_t backend; std::uint8_t strideHint; std::uint32_t blobOfs; std::uint32_t blobBytes;
            };
            std::vector<InstanceRec> instances;
            for (std::uint32_t i = 0; i < instanceCount; ++i) {
                InstanceRec rec;
                rec.entityId = r.u64();
                rec.classIndex = r.u32();
                rec.propertyCount = r.u32();
                rec.backend = r.u8();
                rec.strideHint = r.u8();
                (void)r.u16();
                rec.blobOfs = r.u32();
                rec.blobBytes = r.u32();
                (void)r.u32();
                instances.push_back(rec);
            }
            std::size_t blobEnd = 16 + static_cast<std::size_t>(classCount) * ScrpClassBytes +
                                  static_cast<std::size_t>(propertyCount) * ScrpPropertyBytes +
                                  static_cast<std::size_t>(instanceCount) * ScrpInstanceBytes;
            for (const auto& rec : instances)
                blobEnd = std::max<std::size_t>(blobEnd,
                    rec.blobOfs + static_cast<std::size_t>(rec.blobBytes));
            const auto tableOffset = blobEnd;
            if (scrp->payload.size() < tableOffset) throw std::runtime_error("SCRP: truncated blobs");
            const auto tableSize = scrp->payload.size() - tableOffset;
            for (const auto& rec : instances) {
                const auto entity = entityIndex.find(rec.entityId);
                if (entity == entityIndex.end() || rec.classIndex >= classes.size()) continue;
                auto& target = document.entities[entity->second];
                target.script.classGuid = classes[rec.classIndex].guid;
                target.script.backend = static_cast<scripting::ScriptBackend>(rec.backend);
                target.script.strideHint = rec.strideHint;
                target.script.properties.clear();
                target.script.properties.reserve(rec.propertyCount);
                if (static_cast<std::size_t>(rec.blobOfs) + rec.blobBytes > scrp->payload.size())
                    throw std::runtime_error("SCRP: blob out of bounds");
                ByteReader br(scrp->payload.subspan(rec.blobOfs, rec.blobBytes));
                for (std::uint32_t p = 0; p < rec.propertyCount; ++p) {
                    const auto type = br.u8();
                    (void)br.u8(); (void)br.u8(); (void)br.u8();
                    const auto nameId = br.u32();
                    const auto slot = br.take(16);
                    (void)br.u32(); (void)br.u32();
                    if (nameId >= propertyNames.size()) throw std::runtime_error("SCRP: property name id out of range");
                    const auto [nameOfs, nameLen] = propertyNames[nameId];
                    target.script.properties.emplace_back(r.string(nameOfs, nameLen, tableOffset, tableSize),
                                                          decodeValue16(slot.data(), type));
                }
            }
        }

        if (const auto* layr = findChunk("LAYR")) {
            ByteReader r(layr->payload);
            const auto count = r.u32();
            const auto tableOffset = 4 + static_cast<std::size_t>(count) * LayrRecordBytes;
            if (layr->payload.size() < tableOffset) throw std::runtime_error("LAYR: truncated records");
            const auto tableSize = layr->payload.size() - tableOffset;
            document.layers.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                auto& layer = document.layers[i];
                layer.id = r.u64();
                const auto nameOfs = r.u32(); const auto nameLen = r.u32();
                layer.visible = r.u32() != 0;
                layer.frozen = r.u32() != 0;
                (void)r.u32(); (void)r.u32();
                layer.name = r.string(nameOfs, nameLen, tableOffset, tableSize);
            }
        }

        if (const auto* ente = findChunk("ENTE")) {
            ByteReader r(ente->payload);
            const auto count = r.u32();
            const auto tableOffset = 4 + static_cast<std::size_t>(count) * EnteRecordBytes;
            if (ente->payload.size() < tableOffset) throw std::runtime_error("ENTE: truncated records");
            const auto tableSize = ente->payload.size() - tableOffset;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto id = r.u64();
                const auto parentId = r.u64();
                const auto assetOfs = r.u32(); const auto assetLen = r.u32();
                const auto flags = r.u32();
                (void)flags; // Reserved by ENTE v1; retained for forward-compatible decoding.
                (void)r.u32();
                const auto entity = entityIndex.find(id);
                if (entity == entityIndex.end()) continue;
                auto& target = document.entities[entity->second];
                target.parentId = parentId;
                if (assetLen != 0)
                    target.assetPath = r.string(assetOfs, assetLen, tableOffset, tableSize);
            }
        }

        if (const auto* matr = findChunk("MATR")) {
            ByteReader r(matr->payload);
            const auto count = r.u32();
            const auto tableOffset = 4 + static_cast<std::size_t>(count) * MatrRecordBytes;
            if (matr->payload.size() < tableOffset) throw std::runtime_error("MATR: truncated records");
            const auto tableSize = matr->payload.size() - tableOffset;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto id = r.u64();
                std::uint32_t texOfs[4]; std::uint32_t texLen[4];
                for (unsigned t = 0; t < 4; ++t) { texOfs[t] = r.u32(); texLen[t] = r.u32(); }
                LevelMaterial material;
                for (unsigned t = 0; t < 4; ++t)
                    if (texLen[t] != 0)
                        material.textureLayers[t] = r.string(texOfs[t], texLen[t], tableOffset, tableSize);
                material.diffuseR = static_cast<int>(r.f32()); material.diffuseG = static_cast<int>(r.f32());
                material.diffuseB = static_cast<int>(r.f32()); material.diffuseA = static_cast<int>(r.f32());
                material.ambientR = static_cast<int>(r.f32()); material.ambientG = static_cast<int>(r.f32());
                material.ambientB = static_cast<int>(r.f32());
                material.specularR = static_cast<int>(r.f32()); material.specularG = static_cast<int>(r.f32());
                material.specularB = static_cast<int>(r.f32());
                material.emissiveR = static_cast<int>(r.f32()); material.emissiveG = static_cast<int>(r.f32());
                material.emissiveB = static_cast<int>(r.f32());
                material.shininess = r.f32();
                const auto flags = r.u32();
                material.wireframe = (flags & 1u) != 0;
                material.lighting = (flags & 2u) != 0;
                material.backfaceCulling = (flags & 4u) != 0;
                material.transparent = (flags & 8u) != 0;
                (void)r.u32(); (void)r.u32(); (void)r.u32();
                const auto entity = entityIndex.find(id);
                if (entity == entityIndex.end()) continue;
                document.entities[entity->second].material = std::move(material);
            }
        }

        if (const auto* r2ds = findChunk("R2DS")) {
            if (r2ds->payload.size() < R2dsRecordBytes) throw std::runtime_error("R2DS: truncated record");
            ByteReader r(r2ds->payload);
            auto& rs = document.renderSettings2D;
            rs.pixelsPerUnit = r.u32();
            rs.cameraWidth = r.f32();
            rs.cameraHeight = r.f32();
            rs.ambientR = static_cast<int>(r.f32());
            rs.ambientG = static_cast<int>(r.f32());
            rs.ambientB = static_cast<int>(r.f32());
            rs.ySortGlobal = r.u32() != 0;
        }

        if (const auto* subl = findChunk("SUBL")) {
            ByteReader r(subl->payload);
            const auto count = r.u32();
            const auto tableOffset = 4 + static_cast<std::size_t>(count) * SublRecordBytes;
            if (subl->payload.size() < tableOffset) throw std::runtime_error("SUBL: truncated records");
            const auto tableSize = subl->payload.size() - tableOffset;
            document.subLevels.resize(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                auto& sub = document.subLevels[i];
                const auto pathOfs = r.u32(); const auto pathLen = r.u32();
                sub.enabled = r.u32() != 0;
                sub.offset = {r.f32(), r.f32(), r.f32()};
                (void)r.u32(); (void)r.u32();
                sub.path = r.string(pathOfs, pathLen, tableOffset, tableSize);
            }
        }

        if (const auto* evnt = findChunk("EVNT")) {
            ByteReader r(evnt->payload);
            const auto count = r.u32();
            const auto headerEnd = 4 + static_cast<std::size_t>(count) * EvntRecordBytes;
            if (evnt->payload.size() < headerEnd) throw std::runtime_error("EVNT: truncated headers");
            struct EvntHead {
                std::uint64_t id, entityId;
                std::uint8_t trigger; bool enabled;
                std::uint32_t pageCount, nameOfs, nameLen;
            };
            std::vector<EvntHead> heads(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                heads[i].id = r.u64();
                heads[i].entityId = r.u64();
                heads[i].trigger = r.u8();
                heads[i].enabled = r.u8() != 0;
                heads[i].pageCount = r.u16();
                heads[i].nameOfs = r.u32();
                heads[i].nameLen = r.u32();
                (void)r.u32();
            }
            struct PendingPage {
                std::size_t eventIndex;
                events::EventPage page;
                std::uint32_t condCount, cmdCount;
                std::vector<std::array<std::uint32_t, 4>> condRefs; // keyOfs, keyLen, textOfs, textLen
                std::vector<std::array<std::uint32_t, 6>> cmdRefs;  // targetOfs, targetLen, nameOfs, nameLen, textOfs, textLen
            };
            std::vector<PendingPage> pages;
            for (std::size_t e = 0; e < heads.size(); ++e) {
                for (std::uint32_t p = 0; p < heads[e].pageCount; ++p) {
                    PendingPage next;
                    next.eventIndex = e;
                    next.condCount = r.u16();
                    next.cmdCount = r.u16();
                    next.page.parallel = r.u8() != 0;
                    next.page.autorun = r.u8() != 0;
                    (void)r.u32(); (void)r.u32(); (void)r.u32();
                    pages.push_back(std::move(next));
                }
            }
            for (auto& entry : pages) {
                for (std::uint32_t c = 0; c < entry.condCount; ++c) {
                    events::EventCondition cond;
                    std::array<std::uint32_t, 4> refs{};
                    refs[0] = r.u32(); refs[1] = r.u32();
                    cond.op = static_cast<events::ConditionOp>(r.u8());
                    (void)r.u8(); (void)r.u8(); (void)r.u8();
                    cond.value = r.f64();
                    refs[2] = r.u32(); refs[3] = r.u32();
                    (void)r.u32();
                    entry.condRefs.push_back(refs);
                    entry.page.conditions.push_back(std::move(cond));
                }
            }
            for (auto& entry : pages) {
                for (std::uint32_t c = 0; c < entry.cmdCount; ++c) {
                    events::EventCommandData cmd;
                    std::array<std::uint32_t, 6> refs{};
                    cmd.type = static_cast<events::EventCommand>(r.u8());
                    (void)r.u8(); (void)r.u8(); (void)r.u8();
                    refs[0] = r.u32(); refs[1] = r.u32();
                    refs[2] = r.u32(); refs[3] = r.u32();
                    cmd.x = r.f64(); cmd.y = r.f64(); cmd.z = r.f64(); cmd.value = r.f64();
                    refs[4] = r.u32(); refs[5] = r.u32();
                    (void)r.u32(); (void)r.u32();
                    entry.cmdRefs.push_back(refs);
                    entry.page.commands.push_back(std::move(cmd));
                }
            }
            // The ChunkBuilder appends the string table after the command area;
            // strings can only be resolved once every record has been read.
            const auto tableOffset = r.pos;
            const auto tableSize = evnt->payload.size() - tableOffset;
            for (auto& entry : pages) {
                for (std::size_t i = 0; i < entry.page.conditions.size(); ++i) {
                    auto& cond = entry.page.conditions[i];
                    const auto& refs = entry.condRefs[i];
                    if (refs[1] != 0) cond.key = r.string(refs[0], refs[1], tableOffset, tableSize);
                    if (refs[3] != 0) cond.text = r.string(refs[2], refs[3], tableOffset, tableSize);
                }
                for (std::size_t i = 0; i < entry.page.commands.size(); ++i) {
                    auto& cmd = entry.page.commands[i];
                    const auto& refs = entry.cmdRefs[i];
                    if (refs[1] != 0) cmd.target = r.string(refs[0], refs[1], tableOffset, tableSize);
                    if (refs[3] != 0) cmd.name = r.string(refs[2], refs[3], tableOffset, tableSize);
                    if (refs[5] != 0) cmd.text = r.string(refs[4], refs[5], tableOffset, tableSize);
                }
            }
            document.events.resize(count);
            for (std::size_t p = 0; p < pages.size(); ++p) {
                auto& event = document.events[pages[p].eventIndex];
                event.pages.push_back(std::move(pages[p].page));
            }
            for (std::size_t e = 0; e < heads.size(); ++e) {
                auto& event = document.events[e];
                event.id = heads[e].id;
                event.entityId = heads[e].entityId;
                event.trigger = static_cast<events::EventTrigger>(heads[e].trigger);
                event.enabled = heads[e].enabled;
                event.name = r.string(heads[e].nameOfs, heads[e].nameLen, tableOffset, tableSize);
            }
        }

        out = std::move(document);
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

} // namespace irrcry::level::elbin
