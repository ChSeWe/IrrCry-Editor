#pragma once

#include "streaming/WorldStreaming.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace irrcry::streaming::cssp {

enum class Importance : std::uint8_t { Ambient, Gameplay, CriticalPhysics, Player };

struct Config {
    float sectorSize{64.0f};
    float verticalBucketSize{64.0f};
    float nearDistance{64.0f};
    float mediumDistance{192.0f};
    float farDistance{512.0f};
};

struct SectorCoord {
    std::int32_t x{}, y{}, z{};
    friend bool operator==(const SectorCoord&, const SectorCoord&) = default;
};
struct SectorCoordHash { std::size_t operator()(const SectorCoord&) const noexcept; };

struct EntityDesc {
    std::uint64_t id{};
    Vec3 position{};
    Importance importance{Importance::Ambient};
    bool visible{true};
    bool moving{};
    std::uint8_t forcedStride{0}; // Rev. 11: explicit stride hint 1/2/4/8; 0 = automatic classification
};

struct EntitySchedule {
    std::uint64_t id{};
    SectorCoord sector{};
    std::uint8_t stride{8};
    std::uint8_t slot{};
};

struct PromotionEvent {
    std::uint64_t entityId{};
    std::uint64_t frame{};
    std::string reason;
};

struct Stats {
    std::size_t entities{};
    std::size_t sectors{};
    std::size_t due{};
    std::size_t promotions{};
    std::array<std::size_t, 4> strideCounts{}; // stride 1, 2, 4, 8
};

/**
 * Chrono-Stride scheduler. Entities are indexed in 64m X/Z sectors with a separate
 * vertical bucket. Only the due ring bucket is traversed on a frame; the scheduler
 * never scans the full entity population to find due work.
 */
class ChronoStrideScheduler final {
public:
    explicit ChronoStrideScheduler(Config config = {});

    bool upsert(const EntityDesc& entity, Vec3 cameraPosition, std::uint64_t frame);
    bool remove(std::uint64_t entityId);
    bool refresh(std::uint64_t entityId, Vec3 cameraPosition, std::uint64_t frame);
    bool updatePosition(std::uint64_t entityId, Vec3 position, Vec3 cameraPosition,
                        std::uint64_t frame);

    /** Promote a collision/interaction participant to stride 1 immediately. */
    bool promote(std::uint64_t entityId, std::uint64_t frame, std::string reason);
    void collectDue(std::uint64_t frame, std::vector<std::uint64_t>& output);
    std::vector<std::uint64_t> collectDue(std::uint64_t frame);

    [[nodiscard]] const EntitySchedule* find(std::uint64_t entityId) const noexcept;
    [[nodiscard]] SectorCoord sectorFor(Vec3 position) const noexcept;
    [[nodiscard]] std::vector<PromotionEvent> consumePromotions();
    [[nodiscard]] Stats stats() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return entities_.size(); }
    void clear() noexcept;

private:
    struct State { EntityDesc desc; EntitySchedule schedule; };
    Config config_;
    std::unordered_map<std::uint64_t, State> entities_;
    std::unordered_map<SectorCoord, std::unordered_set<std::uint64_t>, SectorCoordHash> sectors_;
    // [stride-index][phase]. Stale entries are lazily discarded during bucket traversal.
    std::array<std::array<std::vector<std::uint64_t>, 8>, 4> ring_;
    std::unordered_set<std::uint64_t> promotedThisFrame_;
    std::vector<PromotionEvent> promotions_;

    [[nodiscard]] std::uint8_t chooseStride(const EntityDesc&, Vec3 camera) const noexcept;
    [[nodiscard]] std::uint8_t chooseSlot(std::uint64_t id, SectorCoord, std::uint8_t stride) const noexcept;
    void reschedule(State&, Vec3 camera, std::uint64_t frame);
    void indexSector(std::uint64_t id, SectorCoord sector);
    void unindexSector(std::uint64_t id, SectorCoord sector);
};

} // namespace irrcry::streaming::cssp
