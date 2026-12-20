#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace irrcry::events {
using EventId = std::uint32_t;
constexpr EventId hashEvent(std::string_view s) noexcept {
    EventId h = 2166136261u;
    for (char c : s) { h ^= static_cast<unsigned char>(c); h *= 16777619u; }
    return h;
}
struct EventHeader { EventId id{}; std::uint8_t priority{}; bool handled{}; std::uint8_t size{}; };
struct EventView { EventHeader header; std::span<const std::byte> payload; };
struct EventStats { std::uint64_t published{}, dispatched{}, dropped{}; };

// Fixed-size payloads and a bounded double-buffer queue: publishing never allocates.
class EventBus final {
public:
    static constexpr std::size_t PayloadBytes = 64;
    static constexpr std::size_t QueueCapacity = 1024;
    static constexpr std::size_t MaxListenersPerEvent = 128;
    static constexpr std::size_t MaxDispatchCallbacks = MaxListenersPerEvent * 2;
    using Callback = std::function<void(EventView&)>;
    using Token = std::uint64_t;
    Token subscribe(EventId id, Callback cb);
    Token subscribeAny(Callback cb) { return subscribe(0, std::move(cb)); }
    bool unsubscribe(Token token);
    void publishImmediate(EventId id, std::span<const std::byte> payload = {}, std::uint8_t priority = 0);
    bool enqueue(EventId id, std::span<const std::byte> payload = {}, std::uint8_t priority = 0) noexcept;
    std::size_t dispatchQueued(std::size_t maxEvents = QueueCapacity);
    EventStats stats() const noexcept;
    template<class T> bool enqueue(EventId id, const T& value, std::uint8_t priority = 0) noexcept {
        static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= PayloadBytes);
        return enqueue(id, {reinterpret_cast<const std::byte*>(&value), sizeof(T)}, priority);
    }
    template<class T> void publishImmediate(EventId id, const T& value, std::uint8_t priority = 0) {
        static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= PayloadBytes);
        publishImmediate(id, {reinterpret_cast<const std::byte*>(&value), sizeof(T)}, priority);
    }
private:
    struct Record { EventHeader header{}; std::array<std::byte, PayloadBytes> data{}; };
    struct Buffer { std::array<Record, QueueCapacity> records{}; std::size_t count{}; };
    struct Listener { Token token{}; std::shared_ptr<Callback> callback; };
    void dispatch(EventView& view);
    mutable std::mutex mutex_;
    std::unordered_map<EventId, std::vector<Listener>> listeners_;
    std::unordered_map<Token, EventId> tokens_;
    std::array<Buffer, 2> buffers_{};
    unsigned writeIndex_{};
    std::atomic<Token> nextToken_{1};
    std::atomic<std::uint64_t> published_{0}, dispatched_{0}, dropped_{0};
};

struct EntityEvent { std::uint64_t entity{}; };
struct ActionEvent { std::uint32_t action{}; float value{}; };
struct AxisEvent { std::uint32_t action{}; float x{}, y{}; };
struct PhysicsEvent { std::uint64_t entityA{}, entityB{}; float x{}, y{}, z{}; };
struct NamedEventPayload { std::uint64_t entity{}; std::uint8_t payloadSize{}; char payload[55]{}; };
inline constexpr EventId OnEntitySpawned = hashEvent("OnEntitySpawned");
inline constexpr EventId OnEntityDestroyed = hashEvent("OnEntityDestroyed");
inline constexpr EventId OnActionPressed = hashEvent("OnActionPressed");
inline constexpr EventId OnActionReleased = hashEvent("OnActionReleased");
inline constexpr EventId OnAxisChanged = hashEvent("OnAxisChanged");
inline constexpr EventId OnCollisionEnter = hashEvent("OnCollisionEnter");
inline constexpr EventId OnCollisionExit = hashEvent("OnCollisionExit");
inline constexpr EventId OnTriggerEnter = hashEvent("OnTriggerEnter");
inline constexpr EventId OnTriggerExit = hashEvent("OnTriggerExit");
inline constexpr EventId OnAnimationEvent = hashEvent("OnAnimationEvent");
}
