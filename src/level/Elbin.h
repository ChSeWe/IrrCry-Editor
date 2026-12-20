#pragma once
#include "level/ELevel.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace irrcry::level::elbin {

/**
 * Rev. 11 cooked level binary (.elbin).
 *
 * File layout:
 *   - 64-byte header: magic "ELVLBIN\0", version, flags, chunk count, header CRC32,
 *     total file size, reserved. The CRC covers the header with its own field zeroed.
 *   - chunk directory: chunkCount * 32-byte entries (fourcc, codec, offset,
 *     stored size, raw size, payload CRC32, flags, reserved).
 *   - chunk payloads, each starting at a 16- or 32-byte boundary; every record
 *     inside a chunk is a fixed-size structure so runtime loads need no string
 *     or type lookups (SCRP property values are typed blobs; names live in a
 *     per-chunk string table used only for binding).
 *
 * Chunks: META, ENTT, COMP, PREF, GRID, STRD, SCRP.
 * Compression: per chunk, LZ4 or Zstd; the codec is chosen per chunk in CookOptions.
 */
inline constexpr std::uint32_t FormatVersion = 1;
inline constexpr std::uint32_t HeaderBytes = 64;
inline constexpr std::uint32_t ChunkEntryBytes = 32;
inline constexpr char Magic[8] = {'E', 'L', 'V', 'L', 'B', 'I', 'N', '\0'};

enum class Codec : std::uint32_t { None = 0, Lz4 = 1, Zstd = 2 };

struct CookOptions final {
    Codec codec{Codec::None};
    std::uint32_t chunkAlignment{16}; // 16 or 32
};

struct ChunkInfo final {
    std::string id;
    Codec codec{Codec::None};
    std::uint32_t offset{};
    std::uint32_t storedSize{};
    std::uint32_t rawSize{};
    std::uint32_t crc32{};
};

struct InspectResult final {
    std::uint32_t version{};
    std::uint32_t flags{};
    std::uint64_t totalSize{};
    bool headerCrcOk{};
    std::vector<ChunkInfo> chunks;
};

/** Serializes the authoring document into the cooked binary. */
bool cook(const LevelDocument& document, const CookOptions& options, std::vector<std::byte>& out,
          std::string* error = nullptr);

/** Validates and decodes a cooked level back into the authoring document. */
bool parse(std::span<const std::byte> bytes, LevelDocument& out, std::string* error = nullptr);

/** Header/chunk-directory level inspection without full decode. */
bool inspect(std::span<const std::byte> bytes, InspectResult& out, std::string* error = nullptr);

/** True when the requested codec is compiled into this build (None always is). */
[[nodiscard]] bool codecAvailable(Codec codec) noexcept;

/** CRC32 (same polynomial as the DSJ-FBS journal) over raw bytes. */
[[nodiscard]] std::uint32_t crc32(const std::byte* data, std::size_t size) noexcept;

} // namespace irrcry::level::elbin
