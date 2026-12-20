#pragma once

#include "streaming/WorldStreaming.h"

#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace irrcry::runtime {

enum class AITickLod : std::uint8_t { Near = 0, Medium = 1, Far = 2, Dormant = 3 };

struct AIAgentState {
    std::uint64_t id{};
    streaming::Vec3 position{};
    AITickLod lod{AITickLod::Dormant};
    std::uint32_t intervalFrames{0xffffffffu};
    std::uint64_t nextTickFrame{0xffffffffffffffffull};
    streaming::CellCoord spatialCell{};
};

struct AITickConfig {
    float nearDistance{35.0f};
    float mediumDistance{120.0f};
    float farDistance{320.0f};
    std::uint32_t nearHz{60};
    std::uint32_t mediumHz{18};
    std::uint32_t farHz{3};
    std::uint32_t simulationHz{60};
};

/**
 * Spatially indexed NPC tick scaling. collectDue() visits only the 3x3 XZ buckets around
 * the player (cell width = farDistance), then marks previously active agents outside that
 * window dormant. Far/dormant populations are not distance-tested on every frame.
 */
class AITickScheduler final {
public:
    explicit AITickScheduler(AITickConfig config = {});
    void upsert(std::uint64_t id, streaming::Vec3 position);
    bool remove(std::uint64_t id);
    void clear() noexcept { agents_.clear(); spatialIndex_.clear(); active_.clear(); candidateScratch_.clear(); }
    std::vector<std::uint64_t> collectDue(streaming::Vec3 player, std::uint64_t frame);
    /** Reuses caller capacity; preferred for the per-frame runtime hot path. */
    void collectDue(streaming::Vec3 player, std::uint64_t frame,
                    std::vector<std::uint64_t>& output);
    [[nodiscard]] const AIAgentState* find(std::uint64_t id) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept { return agents_.size(); }
    [[nodiscard]] std::size_t activeCandidateCount() const noexcept { return active_.size(); }

private:
    AITickConfig config_;
    float spatialCellSize_{320.0f};
    std::unordered_map<std::uint64_t, AIAgentState> agents_;
    std::unordered_map<streaming::CellCoord, std::unordered_set<std::uint64_t>,
                       streaming::CellCoordHash> spatialIndex_;
    std::unordered_set<std::uint64_t> active_;
    std::vector<std::uint64_t> candidateScratch_;

    [[nodiscard]] streaming::CellCoord cellFor(streaming::Vec3 position) const noexcept;
    [[nodiscard]] AITickLod classify(float distance) const noexcept;
    [[nodiscard]] std::uint32_t interval(AITickLod lod) const noexcept;
};

} // namespace irrcry::runtime
