#pragma once

#include "streaming/cssp/ChronoStrideScheduler.h"

#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::streaming::cssp {

/** Gameplay/ECS facts that drive stride and importance classification. */
struct GameplayTraits {
    bool player{};
    bool criticalPhysics{};
    bool moving{};
    bool visible{true};
    std::uint8_t strideHint{0}; // Rev. 11: forced stride 1/2/4/8; 0 = automatic classification
};

/** One ECS entity state per frame; ids are the gameplay system's own ids. */
struct GameplayEntityState {
    std::uint64_t id{};
    Vec3 position{};
    GameplayTraits traits;
};

struct FrameSyncResult {
    /** Entities due for a gameplay tick this frame, sorted and deduplicated. */
    std::vector<std::uint64_t> due;
    std::size_t registered{};
    std::size_t updated{};
    std::size_t removed{};
};

/**
 * Rev. 10 headless bridge between gameplay/ECS systems and a ChronoStride scheduler.
 * Gameplay code registers entities as they spawn, updates them as they move, and
 * promotes contact/interaction participants; frameSync() takes the authoritative
 * per-frame entity list (registering new ids, updating changed ones, removing stale
 * ones) and returns the ids due for this frame's gameplay tick. Promotion events stay
 * in the scheduler queue and are consumed by the runtime backend (dispatchCsspTicks /
 * stridePromoted), so this layer never drains them itself.
 */
class CsspEntitySync final {
public:
    explicit CsspEntitySync(ChronoStrideScheduler& scheduler);

    /** Registers or re-registers a single entity (importance derived from traits). */
    bool registerEntity(const GameplayEntityState& state, Vec3 camera, std::uint64_t frame);
    /** Refreshes an entity whose position and/or gameplay traits changed. */
    bool updateEntity(const GameplayEntityState& state, Vec3 camera, std::uint64_t frame);
    bool unregisterEntity(std::uint64_t id);

    /** Critical-contact/interaction hook: promotes the participant to stride 1. */
    bool promoteForContact(std::uint64_t id, std::uint64_t frame, std::string reason);

    /**
     * Authoritative per-frame sync from the ECS snapshot. Ids missing from the list are
     * removed from the scheduler; duplicate ids in one frame keep the last state.
     */
    FrameSyncResult frameSync(std::span<const GameplayEntityState> states, Vec3 camera, std::uint64_t frame);

    [[nodiscard]] std::size_t trackedCount() const noexcept { return tracked_.size(); }
    [[nodiscard]] static Importance importanceFor(const GameplayTraits& traits) noexcept;

private:
    struct Tracked {
        Vec3 position;
        GameplayTraits traits;
    };
    ChronoStrideScheduler& scheduler_;
    std::unordered_map<std::uint64_t, Tracked> tracked_;
    std::vector<GameplayEntityState> dedupScratch_;
};

} // namespace irrcry::streaming::cssp
