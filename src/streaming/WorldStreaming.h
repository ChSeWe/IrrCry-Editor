#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::streaming {

struct Vec3 { float x{}, y{}, z{}; };
struct CellCoord { std::int32_t x{}, z{}; friend bool operator==(const CellCoord&, const CellCoord&) = default; };
struct CellCoordHash { std::size_t operator()(CellCoord c) const noexcept; };
struct LodResource { std::uint8_t lod{}; std::string asset; std::uint64_t estimatedBytes{}; bool hasCollision{}; };
struct WorldCell {
    CellCoord coord{};
    Vec3 center{};
    float boundsRadius{1.0f};
    std::vector<LodResource> lods; // LOD0 is highest detail; LOD3 is farthest/cheapest.
    std::string hlodProxy;
    std::string billboardAtlas;
};
struct WorldStreamingConfig {
    float cellSize{128.0f};
    float loadRadius{768.0f};
    float unloadRadius{896.0f};
    float lod0Distance{80.0f};
    float lod1Distance{220.0f};
    float lod2Distance{480.0f};
    float hysteresis{24.0f};
    std::uint32_t cacheLifetimeFrames{180};
    std::size_t maxCachedCells{256};
    std::size_t evaluationsPerFrame{128};
};
struct CellResidency {
    int currentLod{-1};
    std::uint64_t lastTouchedFrame{};
    bool collisionResident{};
    bool hlodProxyRequested{};
    bool billboardAtlasRequested{};
};
enum class StreamResourceKind : std::uint8_t { WorldLod, HlodProxy, Collision, NavigationTile, BillboardAtlas };
struct StreamRequest {
    CellCoord cell{};
    int lod{-1};
    std::string asset;
    std::uint64_t estimatedBytes{};
    bool collision{};
    StreamResourceKind kind{StreamResourceKind::WorldLod};
};
struct StreamPlan {
    std::vector<StreamRequest> load;
    std::vector<StreamRequest> unload;
    std::vector<CellCoord> visible;
    std::size_t cellsEvaluated{};
};

/** World-cell registry and per-frame time-sliced LOD residency planner. */
class WorldStreamer final {
public:
    explicit WorldStreamer(WorldStreamingConfig config = {});
    bool addCell(WorldCell cell);
    bool removeCell(CellCoord coord);
    [[nodiscard]] const WorldCell* findCell(CellCoord coord) const noexcept;
    StreamPlan update(Vec3 camera, std::uint64_t frameIndex, std::size_t evaluationBudget = 0);
    [[nodiscard]] std::optional<CellResidency> residency(CellCoord coord) const;
    void invalidateResidency(CellCoord coord) noexcept; // Invalidate all resources for a cell.
    void invalidateResidency(CellCoord coord, StreamResourceKind kind) noexcept;
    [[nodiscard]] std::size_t residentCellCount() const noexcept;
    [[nodiscard]] const WorldStreamingConfig& config() const noexcept { return config_; }
private:
    WorldStreamingConfig config_;
    std::unordered_map<CellCoord, WorldCell, CellCoordHash> cells_;
    std::unordered_map<CellCoord, CellResidency, CellCoordHash> residency_;
    std::vector<CellCoord> evaluationOrder_;
    std::size_t cursor_{};
    int chooseLod(float distance, int currentLod) const noexcept;
    static float distance(Vec3 a, Vec3 b) noexcept;
    void appendUnload(StreamPlan&, const WorldCell&, CellResidency&);
    void enforceCacheLimit(StreamPlan&, std::uint64_t frameIndex);
};

struct VisibilityCandidate { CellCoord cell{}; Vec3 center{}; float radius{1.0f}; };
struct VisibilityResult { CellCoord cell{}; float distance{}; float projectedPixels{}; bool visible{}; };
/** Round-robin evaluator; callers supply a projection scale and cull threshold. */
class TimeSlicedVisibility final {
public:
    void setCandidates(std::vector<VisibilityCandidate> candidates);
    std::vector<VisibilityResult> evaluate(Vec3 camera, float projectionScale,
                                           float minimumPixels, std::size_t maxPerFrame);
    void evaluate(Vec3 camera, float projectionScale, float minimumPixels,
                  std::size_t maxPerFrame, std::vector<VisibilityResult>& output);
    [[nodiscard]] std::size_t pending() const noexcept { return cursor_ < candidates_.size() ? candidates_.size() - cursor_ : 0; }
private: std::vector<VisibilityCandidate> candidates_; std::size_t cursor_{};
};

struct NavMeshTile {
    CellCoord coord{};
    std::string asset;
    std::uint64_t estimatedBytes{};
};
struct NavTilePlan {
    std::vector<NavMeshTile> load;
    std::vector<NavMeshTile> unload;
};
/** Keeps only navigation tiles in the player's active radius resident. */
class NavMeshTileStreamer final {
public:
    explicit NavMeshTileStreamer(int activeRadius = 2);
    bool setTiles(std::vector<NavMeshTile> tiles);
    NavTilePlan update(CellCoord playerTile);
    [[nodiscard]] bool isResident(CellCoord tile) const noexcept;
    /** Remove a failed tile from the resident set so update() can request it again. */
    void invalidate(CellCoord tile) noexcept;
    [[nodiscard]] std::size_t residentCount() const noexcept { return resident_.size(); }
private:
    int radius_;
    std::unordered_map<CellCoord, NavMeshTile, CellCoordHash> tiles_;
    std::unordered_map<CellCoord, NavMeshTile, CellCoordHash> resident_;
};

} // namespace irrcry::streaming
