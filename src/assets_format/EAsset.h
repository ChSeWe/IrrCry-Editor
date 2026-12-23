#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::assetfmt {

enum class AssetType : std::uint32_t {
    Unknown=0, Mesh=1, Texture=2, Material=3, MaterialInstance=4, Shader=5,
    ShaderCache=6, Audio=7, Scene=8, Graph=9, InputActions=10, UILayout=11,
    Font=12, Animation=13, Prefab=14,
    // Extended 2D/3D authoring and cooked asset types. Values are append-only:
    // existing .easset type IDs remain stable across revisions.
    SkeletalMesh=15, AnimationLibrary=16, BlendSpace=17,
    Sprite=18, SpriteAtlas=19, Flipbook=20, TileSet=21, TileMapLayer=22,
    CanvasTexture2D=23, RenderTexture=24, ShaderInclude=25,
    ShaderWarmupCollection=26, ShadowMesh=27, Spline=28,
    NavigationMesh=29, NavigationPolygon=30, PhysicsMaterial2D=31,
    PhysicsMaterial3D=32, DataAsset=33, DataTable=34, CurveTable=35,
    InputAction=36, AudioRandomizer=37, AudioInteractive=38,
    LocalizationTable=39, UITheme=40, UIElement=41,
    FacialAnimation=42, CinematicSequence=43, VehicleDefinition=44,
    EquipmentPack=45, ParticleEffect=46, LensFlare=47,
    EnvironmentPreset=48, TerrainTile=49, VegetationSet=50,
    RawFile=0x7fffffffu
};
enum HeaderFlags : std::uint16_t { Compressed=1u<<0, HasDependencies=1u<<1, Streaming=1u<<2 };
enum class Compression : std::uint8_t { None=0, LZ4=1, Zstd=2 };

struct Guid final {
    std::array<std::uint8_t,16> bytes{};
    Guid() = default;
    Guid(std::string_view text) noexcept { *this = text; }
    Guid& operator=(std::string_view text) noexcept;
    [[nodiscard]] static Guid fromBytes(std::span<const std::uint8_t,16> value) noexcept;
    [[nodiscard]] static bool parseUuid(std::string_view text, Guid& output) noexcept;
    [[nodiscard]] std::string toString() const;
    [[nodiscard]] bool isZero() const noexcept;
    friend bool operator==(const Guid&, const Guid&) = default;
};

struct Chunk final {
    std::uint32_t id{};                 // FourCC, e.g. 'DATA', 'META', 'DEPS'
    Compression compression{Compression::None};
    std::uint8_t alignment{16};         // power of two, <= 64
    std::uint16_t flags{};
    std::vector<std::byte> bytes;
};
struct Asset final {
    std::uint16_t version{1};
    std::uint16_t headerFlags{};
    AssetType type{AssetType::Unknown};
    Guid guid{};
    std::vector<Guid> dependencies;
    std::vector<Chunk> chunks;
};

[[nodiscard]] constexpr std::uint32_t fourCC(char a,char b,char c,char d) noexcept {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(b))<<8u) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(c))<<16u) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(d))<<24u);
}
inline constexpr std::uint32_t ChunkMeta=fourCC('M','E','T','A');
inline constexpr std::uint32_t ChunkData=fourCC('D','A','T','A');
inline constexpr std::uint32_t ChunkDeps=fourCC('D','E','P','S');
inline constexpr std::uint32_t ChunkShader=fourCC('S','H','D','R');

std::uint32_t crc32(std::span<const std::byte>) noexcept;
std::uint64_t hash64(std::span<const std::byte>) noexcept;
std::uint64_t hashPath64(std::string_view normalizedPath) noexcept;
[[nodiscard]] bool supportsCompression(Compression codec) noexcept;
bool writeEAsset(const std::filesystem::path&, const Asset&, std::string* error=nullptr);
bool readEAsset(const std::filesystem::path&, Asset&, std::string* error=nullptr);
bool readEAssetBytes(std::span<const std::byte>, Asset&, std::string* error=nullptr);

struct EpakSource final { Guid guid{}; std::string path; std::vector<std::byte> bytes; std::uint32_t flags{}; };
struct EpakEntry final { Guid guid{}; std::uint64_t pathHash64{}, offset{}, size{}; std::uint32_t flags{}; };
struct Epak final {
    std::filesystem::path file;
    std::vector<EpakEntry> entries;
    [[nodiscard]] const EpakEntry* find(const Guid&) const noexcept;
    [[nodiscard]] const EpakEntry* findPath(std::string_view normalizedPath) const noexcept;
    bool read(const EpakEntry&, std::vector<std::byte>&, std::string* error=nullptr) const;
};
bool writeEpak(const std::filesystem::path&, std::span<const EpakSource>, std::string* error=nullptr);
bool readEpak(const std::filesystem::path&, Epak&, std::string* error=nullptr);

} // namespace irrcry::assetfmt
