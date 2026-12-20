#include "events/EventBus.h"
#include "runtime/Profiler.h"
#include <algorithm>
#include <cstring>

namespace irrcry::events {
EventBus::Token EventBus::subscribe(EventId id, Callback cb) {
    if (!cb) return 0;
    const Token t = nextToken_.fetch_add(1, std::memory_order_relaxed);
    if (t == 0) return 0;
    auto callback = std::make_shared<Callback>(std::move(cb));
    std::lock_guard lock(mutex_);
    auto& listeners = listeners_[id];
    if (listeners.size() >= MaxListenersPerEvent) return 0;
    listeners.push_back({t, std::move(callback)});
    tokens_[t] = id;
    return t;
}
bool EventBus::unsubscribe(Token t) {
    std::lock_guard lock(mutex_); auto it = tokens_.find(t); if (it == tokens_.end()) return false;
    auto li = listeners_.find(it->second); if (li != listeners_.end()) {
        auto& v = li->second; v.erase(std::remove_if(v.begin(), v.end(), [t](const auto& p){return p.token==t;}), v.end());
        if (v.empty()) listeners_.erase(li);
    } tokens_.erase(it); return true;
}
void EventBus::dispatch(EventView& view) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Events.Dispatch");
    // Fixed-capacity stack snapshot; callbacks are shared so dispatch does not
    // allocate or copy potentially heap-owning std::function objects per event.
    std::array<std::shared_ptr<Callback>, MaxDispatchCallbacks> callbacks{};
    std::size_t count = 0;
    {
        std::lock_guard lock(mutex_);
        auto append = [&](EventId id) {
            auto it = listeners_.find(id);
            if (it == listeners_.end()) return;
            for (const auto& listener : it->second) {
                if (count < callbacks.size()) callbacks[count++] = listener.callback;
            }
        };
        append(view.header.id);
        if (view.header.id != 0) append(0);
    }
    for (std::size_t i = 0; i < count; ++i) {
        (*callbacks[i])(view);
        if (view.header.handled) break;
    }
    dispatched_.fetch_add(1, std::memory_order_relaxed);
}

void EventBus::publishImmediate(EventId id, std::span<const std::byte> payload, std::uint8_t priority) {
    if (payload.size()>PayloadBytes) { dropped_.fetch_add(1); return; }
    Record r; r.header={id,priority,false,static_cast<std::uint8_t>(payload.size())};
    if(!payload.empty()) std::memcpy(r.data.data(),payload.data(),payload.size());
    EventView v{r.header,{r.data.data(),payload.size()}}; published_.fetch_add(1); dispatch(v);
}
bool EventBus::enqueue(EventId id, std::span<const std::byte> payload, std::uint8_t priority) noexcept {
    if(payload.size()>PayloadBytes) { dropped_.fetch_add(1); return false; }
    std::lock_guard lock(mutex_); auto& b=buffers_[writeIndex_]; if(b.count==QueueCapacity) { dropped_.fetch_add(1); return false; }
    auto& r=b.records[b.count++]; r.header={id,priority,false,static_cast<std::uint8_t>(payload.size())};
    if (!payload.empty()) std::memcpy(r.data.data(), payload.data(), payload.size());
    published_.fetch_add(1, std::memory_order_relaxed);
    return true;
}
std::size_t EventBus::dispatchQueued(std::size_t maxEvents) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Events.Queue");
    Buffer local;
    {
        std::lock_guard lock(mutex_);
        const unsigned read = writeIndex_;
        writeIndex_ ^= 1u;
        auto& pending = buffers_[read];
        local.count = std::min(pending.count, maxEvents);
        std::copy_n(pending.records.begin(), local.count, local.records.begin());

        // Preserve the unprocessed tail in the next write buffer. Producers are
        // excluded by mutex_ here, so newly enqueued events are appended after it.
        auto& next = buffers_[writeIndex_];
        const std::size_t remaining = pending.count - local.count;
        if (remaining > QueueCapacity - next.count) {
            // This should not occur with the double-buffer invariant; fail closed
            // rather than overwrite records if a future caller breaks that invariant.
            dropped_.fetch_add(remaining - (QueueCapacity - next.count), std::memory_order_relaxed);
        }
        const std::size_t keep = std::min(remaining, QueueCapacity - next.count);
        std::copy_n(pending.records.begin() + static_cast<std::ptrdiff_t>(local.count),
                    keep,
                    next.records.begin() + static_cast<std::ptrdiff_t>(next.count));
        next.count += keep;
        pending.count = 0;
    }
    std::stable_sort(local.records.begin(),
                     local.records.begin() + static_cast<std::ptrdiff_t>(local.count),
                     [](const Record& a, const Record& b) { return a.header.priority > b.header.priority; });
    for (std::size_t i = 0; i < local.count; ++i) {
        auto& record = local.records[i];
        EventView view{record.header, {record.data.data(), record.header.size}};
        dispatch(view);
    }
    return local.count;
}
EventStats EventBus::stats() const noexcept { return {published_.load(),dispatched_.load(),dropped_.load()}; }
}
