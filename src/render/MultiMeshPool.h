#pragma once

#include "core/Types.h"

#include <cstdint>
#include <shared_mutex>
#include <string>
#include <vector>

namespace irrcry::render {

struct MultiMeshHandle final {
    std::uint32_t index{UINT32_MAX};
    std::uint32_t generation{};
    [[nodiscard]] bool valid() const noexcept { return index!=UINT32_MAX && generation!=0; }
    friend bool operator==(const MultiMeshHandle&,const MultiMeshHandle&) = default;
};

struct MultiMeshInstance final {
    std::string meshKey;
    std::string materialKey;
    core::Transform transform;
    std::uint32_t colorRGBA{0xffffffffu};
    bool active{true};
    bool hasBlendShapes{false};
    bool isLight{false};
};

struct MultiMeshBatch final {
    std::string meshKey;
    std::string materialKey;
    std::vector<MultiMeshInstance> instances;
};

struct MultiMeshBuildResult final {
    std::vector<MultiMeshBatch> batches;
    std::size_t ignoredBlendShapeInstances{};
    std::size_t lightInstances{};
    std::vector<std::string> warnings;
};

/** Thread-safe transform/color instance pool grouped by mesh+material. */
class MultiMeshPool final {
public:
    explicit MultiMeshPool(std::size_t capacity = 65536);
    [[nodiscard]] MultiMeshHandle add(MultiMeshInstance instance);
    bool update(MultiMeshHandle handle,const MultiMeshInstance& instance);
    bool remove(MultiMeshHandle handle);
    [[nodiscard]] MultiMeshBuildResult buildBatches(std::size_t recommendedLightLimit = 8) const;
    [[nodiscard]] std::size_t activeCount() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept { return m_capacity; }
    void clear();
private:
    struct Slot { MultiMeshInstance value; std::uint32_t generation{1}; bool occupied{}; };
    [[nodiscard]] bool validUnlocked(MultiMeshHandle handle) const noexcept;
    std::size_t m_capacity;
    mutable std::shared_mutex m_mutex;
    std::vector<Slot> m_slots;
    std::vector<std::uint32_t> m_free;
    std::size_t m_active{};
};

} // namespace irrcry::render
