#pragma once

#include "core/Types.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace irrcry::core {

/** Generation-based entity allocator. EntityId remains a 64-bit opaque handle. */
class EntityManager final {
public:
    [[nodiscard]] EntityId create();
    /** Registers a persisted/externally supplied ID without changing its numeric value. */
    bool adopt(EntityId entity);
    bool destroy(EntityId entity);
    [[nodiscard]] bool isAlive(EntityId entity) const noexcept;
    void clear();
    [[nodiscard]] std::size_t aliveCount() const noexcept { return m_aliveCount; }
    [[nodiscard]] std::size_t capacity() const noexcept { return m_slots.size(); }

private:
    struct Slot { std::uint32_t generation{1}; bool alive{false}; };
    [[nodiscard]] static std::uint32_t indexOf(EntityId id) noexcept;
    [[nodiscard]] static std::uint32_t generationOf(EntityId id) noexcept;
    std::vector<Slot> m_slots;
    std::vector<std::uint32_t> m_free;
    std::size_t m_aliveCount{0};
};

} // namespace irrcry::core
