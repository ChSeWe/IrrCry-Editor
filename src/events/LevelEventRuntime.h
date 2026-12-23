#pragma once
#include "events/LevelEventSystem.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <deque>
#include <string>
#include <optional>
#include <unordered_map>
#include <vector>

namespace irrcry::events {

// Engine-independent command bridge. The host implements the operations it supports;
// a missing handler is reported as an execution error rather than silently succeeding.
struct EventHost {
    std::function<bool(std::string_view)> variableExists;
    std::function<double(std::string_view)> getNumber;
    std::function<bool(std::string_view)> getBoolean;
    std::function<std::string(std::string_view)> getString;
    std::function<std::optional<core::Vec3>(std::string_view)> getVector3;
    std::function<bool(std::uint64_t)> objectExists;
    std::function<std::string(std::uint64_t)> objectName;
    std::function<std::optional<bool>(std::uint64_t)> flowGraphPoint;
    std::function<void(std::string_view, double)> setNumber;
    std::function<void(std::string_view, bool)> setBoolean;
    std::function<void(std::string_view, std::string_view)> setString;
    std::function<bool(const EventCommandData&, std::uint64_t)> execute;
    std::function<void(std::string_view, std::uint64_t, std::string_view)> emitSignal;
    std::function<void(std::string_view)> showMessage;
};

struct EventRuntimeStats {
    std::size_t started{}, completed{}, commandsExecuted{}, commandsFailed{}, budgetYielded{};
};

class LevelEventRuntime final {
public:
    explicit LevelEventRuntime(EventHost host = {});
    void setEvents(const std::vector<LevelEvent>& events);
    // Starts matching events for an incoming trigger. "Interact", "EnterArea",
    // "ExitArea", "Collision", "Animation", "Signal", "Auto", "Parallel".
    std::size_t trigger(std::string_view triggerName, std::uint64_t entityId,
                        std::string_view payload = {});
    // Advance all active event instances by deltaSeconds. Each instance has a command
    // budget to prevent a malformed event from locking the editor/runtime thread.
    void tick(double deltaSeconds, std::size_t commandBudget = 256);
    void stopAll() noexcept;
    [[nodiscard]] std::size_t activeCount() const noexcept { return m_active.size(); }
    [[nodiscard]] const EventRuntimeStats& stats() const noexcept { return m_stats; }
    void resetStats() noexcept { m_stats = {}; }
private:
    struct Instance {
        std::uint64_t eventId{}, entityId{};
        const EventPage* page{};
        std::size_t pc{};
        double waitRemaining{};
        std::string payload;
        std::vector<std::uint64_t> callStack;
        bool parallel{};
    };
    bool startEvent(const LevelEvent&, std::uint64_t, std::string_view,
                    std::vector<std::uint64_t> stack = {});
    const LevelEvent* findEvent(std::uint64_t id) const noexcept;
    bool condition(const EventCommandData&, std::uint64_t) const;
    bool execute(Instance&, const EventCommandData&);
    EventHost m_host;
    std::vector<LevelEvent> m_events;
    std::deque<Instance> m_active;
    EventRuntimeStats m_stats{};
};

} // namespace irrcry::events
