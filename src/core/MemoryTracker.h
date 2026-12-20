#pragma once
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::core {

/**
 * Named allocation buckets with byte budgets, live/peak counters and a leak
 * dump. Subsystems register their pools once (textures, physics, levels ...)
 * and report grow/shrink; the editor reads the summary for the diagnostics
 * dock, the leak report names every bucket that still holds bytes at shutdown.
 * Thread-safe; counter updates are a single mutex-guarded map lookup.
 */
class MemoryTracker final {
public:
    struct Bucket final {
        std::string name;
        std::uint64_t budgetBytes{};
        std::uint64_t liveBytes{};
        std::uint64_t peakBytes{};
        std::uint64_t totalAllocations{};
        bool operator==(const Bucket&) const noexcept = default;
    };

    static MemoryTracker& instance();

    /** Registers (or re-budgets) a bucket. Budget 0 = unlimited. */
    void registerBucket(std::string name, std::uint64_t budgetBytes = 0);

    /** Adds/removes live bytes; clamps at zero and tracks the peak. */
    void record(std::string_view name, std::int64_t deltaBytes);

    /** True when the bucket exceeds its (non-zero) budget. */
    [[nodiscard]] bool overBudget(std::string_view name) const;

    [[nodiscard]] std::vector<Bucket> buckets() const;

    /** Sum over all buckets. */
    [[nodiscard]] std::uint64_t totalLiveBytes() const;

    /**
     * Human-readable report; every over-budget or non-empty bucket appears.
     * Returns "OK" when every bucket is within budget and empty (no leaks).
     */
    [[nodiscard]] std::string report() const;

    void clear();

private:
    MemoryTracker() = default;
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, Bucket> m_buckets;
};

} // namespace irrcry::core
