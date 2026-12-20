#include "core/MemoryTracker.h"

#include <algorithm>
#include <limits>
#include <sstream>

namespace irrcry::core {

MemoryTracker& MemoryTracker::instance() {
    static MemoryTracker tracker;
    return tracker;
}

void MemoryTracker::registerBucket(std::string name, std::uint64_t budgetBytes) {
    const std::lock_guard lock(m_mutex);
    auto& bucket = m_buckets[name];
    bucket.name = name;
    bucket.budgetBytes = budgetBytes;
}

void MemoryTracker::record(std::string_view name, std::int64_t deltaBytes) {
    if (deltaBytes == 0) return;
    const std::lock_guard lock(m_mutex);
    auto it = m_buckets.find(std::string{name});
    if (it == m_buckets.end()) {
        auto& bucket = m_buckets[std::string{name}];
        bucket.name = std::string{name};
        bucket.budgetBytes = 0;
        it = m_buckets.find(std::string{name});
    }
    auto& bucket = it->second;
    if (deltaBytes > 0) {
        const auto grow = static_cast<std::uint64_t>(deltaBytes);
        bucket.liveBytes = bucket.liveBytes > std::numeric_limits<std::uint64_t>::max() - grow
            ? std::numeric_limits<std::uint64_t>::max() : bucket.liveBytes + grow;
        bucket.peakBytes = std::max(bucket.peakBytes, bucket.liveBytes);
        ++bucket.totalAllocations;
    } else {
        const auto shrink = static_cast<std::uint64_t>(-(deltaBytes + 1)) + 1; // avoid UB on INT64_MIN
        bucket.liveBytes = bucket.liveBytes < shrink ? 0 : bucket.liveBytes - shrink;
    }
}

bool MemoryTracker::overBudget(std::string_view name) const {
    const std::lock_guard lock(m_mutex);
    const auto it = m_buckets.find(std::string{name});
    return it != m_buckets.end() && it->second.budgetBytes != 0 && it->second.liveBytes > it->second.budgetBytes;
}

std::vector<MemoryTracker::Bucket> MemoryTracker::buckets() const {
    const std::lock_guard lock(m_mutex);
    std::vector<Bucket> out;
    out.reserve(m_buckets.size());
    for (const auto& [name, bucket] : m_buckets) {
        (void)name;
        out.push_back(bucket);
    }
    std::sort(out.begin(), out.end(), [](const Bucket& a, const Bucket& b) { return a.name < b.name; });
    return out;
}

std::uint64_t MemoryTracker::totalLiveBytes() const {
    const std::lock_guard lock(m_mutex);
    std::uint64_t total = 0;
    for (const auto& [name, bucket] : m_buckets) {
        (void)name;
        total = bucket.liveBytes > std::numeric_limits<std::uint64_t>::max() - total
            ? std::numeric_limits<std::uint64_t>::max() : total + bucket.liveBytes;
    }
    return total;
}

void MemoryTracker::clear() {
    const std::lock_guard lock(m_mutex);
    m_buckets.clear();
}

std::string MemoryTracker::report() const {
    const std::lock_guard lock(m_mutex);
    std::ostringstream out;
    bool leak = false;
    bool over = false;
    for (const auto& [name, bucket] : m_buckets) {
        const bool bucketOver = bucket.budgetBytes != 0 && bucket.liveBytes > bucket.budgetBytes;
        if (bucket.liveBytes == 0 && !bucketOver) continue;
        out << bucket.name << ": " << bucket.liveBytes << " B live (peak " << bucket.peakBytes
            << " B, " << bucket.totalAllocations << " allocations";
        if (bucket.budgetBytes != 0) {
            out << ", budget " << bucket.budgetBytes << " B";
            if (bucketOver) out << " OVER BUDGET";
        }
        out << ")\n";
        leak = leak || bucket.liveBytes != 0;
        over = over || bucketOver;
    }
    if (m_buckets.empty()) return "OK";
    if (!leak && !over) return "OK";
    return out.str();
}

} // namespace irrcry::core
