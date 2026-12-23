#pragma once

#include "core/Types.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::worldtools {

enum class TerrainBrush : std::uint8_t { Raise, Lower, Smooth, Flatten, PaintLayer };

class HeightField final {
public:
    bool reset(std::uint32_t width, std::uint32_t height, float initialHeight = 0.0f);
    bool replaceData(std::uint32_t width, std::uint32_t height, std::vector<float> heights,
                     std::vector<std::uint8_t> layers, std::vector<std::uint8_t> holes);
    [[nodiscard]] std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t height() const noexcept { return height_; }
    [[nodiscard]] float sample(std::uint32_t x, std::uint32_t z) const noexcept;
    [[nodiscard]] std::uint8_t layer(std::uint32_t x, std::uint32_t z) const noexcept;
    bool applyBrush(float centerX, float centerZ, float radius, float strength,
                    float deltaSeconds, TerrainBrush brush, float flattenTarget = 0.0f,
                    std::uint8_t paintLayer = 0);
    // Holes are stored per terrain quad (width-1 by height-1), not per vertex.
    bool setHoleCell(std::uint32_t x, std::uint32_t z, bool hole) noexcept;
    [[nodiscard]] bool isHoleCell(std::uint32_t x, std::uint32_t z) const noexcept;
    bool applyHoleBrush(float centerX, float centerZ, float radius, bool hole);
    [[nodiscard]] const std::vector<std::uint8_t>& holes() const noexcept { return holes_; }
    // Portable PGM heightmaps: P2 ASCII and P5 binary, 8/16-bit samples.
    bool loadHeightmapPgm(const std::filesystem::path& path, float minimumHeight,
                          float maximumHeight, std::string* error = nullptr);
    bool saveHeightmapPgm(const std::filesystem::path& path, float minimumHeight,
                          float maximumHeight, std::uint16_t maximumSample = 65535,
                          std::string* error = nullptr) const;
    [[nodiscard]] const std::vector<float>& heights() const noexcept { return heights_; }
    [[nodiscard]] const std::vector<std::uint8_t>& layers() const noexcept { return layers_; }
private:
    std::uint32_t width_{}, height_{};
    std::vector<float> heights_;
    std::vector<std::uint8_t> layers_;
    std::vector<std::uint8_t> holes_;
};

struct ScatterSettings final {
    float radius{8.0f};
    float minimumSpacing{1.0f};
    float minimumSlopeDegrees{0.0f};
    float maximumSlopeDegrees{35.0f};
    float minimumMask{0.0f};
    float minimumScale{0.85f};
    float maximumScale{1.15f};
    std::uint32_t seed{0x9E3779B9u};
    std::uint32_t maximumAttemptsPerInstance{24};
};

struct ScatterInstance final {
    core::Vec3 position{};
    float yawDegrees{};
    float uniformScale{1.0f};
    std::uint32_t variant{};
};

using ScalarSampler = std::function<float(float, float)>;
[[nodiscard]] std::vector<ScatterInstance> scatterFoliage(
    core::Vec3 center, std::size_t desiredCount, const ScatterSettings& settings,
    const ScalarSampler& sampleSlopeDegrees = {}, const ScalarSampler& sampleMask = {});
[[nodiscard]] std::vector<ScatterInstance> scatterProps(
    core::Vec3 center, std::size_t desiredCount, const ScatterSettings& settings,
    const ScalarSampler& sampleSlopeDegrees = {}, const ScalarSampler& sampleMask = {});

struct SplineControlPoint final {
    core::Vec3 position{};
    core::Vec3 tangentIn{};
    core::Vec3 tangentOut{};
};
struct SplineSample final {
    core::Vec3 position{};
    core::Vec3 tangent{};
    float distance{};
};
[[nodiscard]] std::vector<SplineSample> sampleBezierSpline(
    const std::vector<SplineControlPoint>& controlPoints, float spacing,
    bool closed = false, unsigned subdivisionsPerSegment = 24);

struct DecalInstance final {
    std::uint64_t id{};
    std::string material;
    core::Vec3 position{};
    core::Vec3 normal{0.0f, 1.0f, 0.0f};
    core::Vec2 size{1.0f, 1.0f};
    float rotationDegrees{};
    float maxDistance{250.0f};
};
struct DecalBatch final {
    std::string material;
    std::vector<std::uint64_t> decalIds;
};
[[nodiscard]] std::vector<DecalBatch> batchVisibleDecals(
    const std::vector<DecalInstance>& decals, core::Vec3 cameraPosition);

struct CellCoord final {
    std::int32_t x{}, z{};
    bool operator==(const CellCoord&) const noexcept = default;
};
struct CellCoordHash final {
    std::size_t operator()(CellCoord c) const noexcept;
};
struct DirtyCell final {
    CellCoord coord{};
    bool rebuildHlod{true};
    bool rebuildStreaming{true};
    bool rebuildNavigation{false};
};

/** Bounded invalidation queue used to hand edited cells to HLOD/streaming/nav bakers. */
class WorldRebuildQueue final {
public:
    explicit WorldRebuildQueue(std::size_t capacity = 4096) : capacity_(capacity ? capacity : 1) {}
    bool markDirty(DirtyCell cell);
    std::size_t markRectangle(CellCoord min, CellCoord max, bool nav = false);
    [[nodiscard]] std::vector<DirtyCell> drain(std::size_t maximum);
    [[nodiscard]] std::size_t pending() const noexcept { return pending_.size(); }
    void clear() noexcept { pending_.clear(); order_.clear(); }
private:
    std::size_t capacity_;
    std::vector<CellCoord> order_;
    std::unordered_map<CellCoord, DirtyCell, CellCoordHash> pending_;
};

} // namespace irrcry::worldtools
