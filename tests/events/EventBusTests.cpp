#include "events/EventBus.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

int main() {
    using namespace irrcry::events;
    EventBus bus;
    int seen = 0;
    auto token = bus.subscribe(hashEvent("test"), [&](EventView& view) {
        assert(view.payload.size() == sizeof(std::uint32_t));
        ++seen;
    });

    std::uint32_t n = 42;
    assert(bus.enqueue(hashEvent("test"), n));
    assert(seen == 0);
    assert(bus.dispatchQueued() == 1);
    assert(seen == 1);
    bus.publishImmediate(hashEvent("test"), n);
    assert(seen == 2);
    assert(bus.unsubscribe(token));
    assert(bus.enqueue(hashEvent("test"), n));
    bus.dispatchQueued();
    assert(seen == 2);
    assert(bus.stats().published == 3);

    // A dispatch budget must defer rather than discard the tail of the queue.
    std::vector<std::uint32_t> received;
    auto orderedToken = bus.subscribe(hashEvent("budget"), [&](EventView& view) {
        std::uint32_t value{};
        assert(view.payload.size() == sizeof(value));
        std::memcpy(&value, view.payload.data(), sizeof(value));
        received.push_back(value);
    });
    for (std::uint32_t value = 0; value < 7; ++value)
        assert(bus.enqueue(hashEvent("budget"), value));
    assert(bus.dispatchQueued(3) == 3);
    assert(received.size() == 3);
    assert(bus.dispatchQueued(3) == 3);
    assert(received.size() == 6);
    assert(bus.dispatchQueued(3) == 1);
    assert((received == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5, 6}));
    assert(bus.unsubscribe(orderedToken));

    int wildcardSeen = 0;
    const auto wildcard = bus.subscribeAny([&](EventView& view) {
        if (view.header.id == hashEvent("wildcard")) ++wildcardSeen;
    });
    assert(wildcard != 0);
    assert(bus.enqueue(hashEvent("wildcard"), n));
    assert(bus.dispatchQueued() == 1 && wildcardSeen == 1);
    assert(bus.unsubscribe(wildcard));

    // New events enqueued by listeners are dispatched in a later sync point.
    int reentrant = 0;
    auto reentrantToken = bus.subscribe(hashEvent("reentrant"), [&](EventView&) {
        ++reentrant;
        if (reentrant == 1) assert(bus.enqueue(hashEvent("reentrant"), n));
    });
    assert(bus.enqueue(hashEvent("reentrant"), n));
    assert(bus.dispatchQueued() == 1);
    assert(reentrant == 1);
    assert(bus.dispatchQueued() == 1);
    assert(reentrant == 2);
    assert(bus.unsubscribe(reentrantToken));
}
