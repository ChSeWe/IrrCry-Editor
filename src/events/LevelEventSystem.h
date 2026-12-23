#pragma once
#include "core/Json.h"
#include "core/Types.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace irrcry::events {
enum class EventTrigger : std::uint8_t { Auto=0, Interact, EnterArea, ExitArea, Collision, Animation, Signal, Parallel };
enum class EventCommand : std::uint8_t { SetVariable=0, Branch, Wait, PlayAnimation, StopAnimation, SetTransform, SetVisibility, SetTile, SpawnEntity, DestroyEntity, PlayAudio, EmitSignal, CallEvent, ChangeLevel, Camera, Message };
enum class ConditionOp : std::uint8_t {
    Equal=0, NotEqual, Greater, GreaterEqual, Less, LessEqual, IsTrue, IsFalse,
    Exists, NotExists, DistanceLess, DistanceGreater, Contains
};
enum class ConditionSource : std::uint8_t { GameVariable=0, Vector3, Object, FlowGraphPoint };
/**
 * A human-readable event predicate. `key` names a game variable/vector property;
 * Object and FlowGraphPoint sources use their stable numeric IDs. The first four
 * members intentionally preserve the legacy aggregate/JSON layout.
 */
struct EventCondition {
    std::string key;
    ConditionOp op{ConditionOp::IsTrue};
    double value{};
    std::string text;
    ConditionSource source{ConditionSource::GameVariable};
    core::Vec3 vectorValue{};
    std::uint64_t objectId{};
    std::uint64_t flowGraphPointId{};
};
struct EventCommandData { EventCommand type{EventCommand::Message}; std::string target; std::string name; double x{},y{},z{},value{}; std::string text; };
struct EventPage { std::vector<EventCondition> conditions; std::vector<EventCommandData> commands; bool parallel{}; bool autorun{}; };
struct LevelEvent { std::uint64_t id{}; std::string name; EventTrigger trigger{EventTrigger::Interact}; std::uint64_t entityId{}; bool enabled{true}; std::vector<EventPage> pages; };
struct EventContext {
    std::uint64_t entityId{};
    std::string trigger;
    std::function<bool(std::string_view)> variableExists;
    std::function<double(std::string_view)> number;
    std::function<bool(std::string_view)> boolean;
    std::function<std::string(std::string_view)> string;
    std::function<std::optional<core::Vec3>(std::string_view)> vector3;
    std::function<bool(std::uint64_t)> objectExists;
    std::function<std::string(std::uint64_t)> objectName;
    std::function<std::optional<bool>(std::uint64_t)> flowGraphPoint;
};

// Flow Graph Condition nodes publish their latest boolean result under the node's
// persistent ID. Level-event conditions can reference that point without coupling
// the event system to a concrete graph/editor implementation.
void publishFlowGraphConditionPoint(std::uint64_t pointId, bool value);
[[nodiscard]] bool readFlowGraphConditionPoint(std::uint64_t pointId, bool* hasValue = nullptr);
void clearFlowGraphConditionPoints() noexcept;
[[nodiscard]] std::string describeCondition(const EventCondition& condition);
struct EventAction { EventCommandData command; std::uint64_t eventId{}; };
class LevelEventSystem final {
public:
 static bool conditionsPass(const EventPage&, const EventContext&);
 static const EventPage* selectPage(const LevelEvent&, const EventContext&);
 static std::vector<EventAction> evaluate(const LevelEvent&, const EventContext&);
 static core::json::Value toJson(const std::vector<LevelEvent>&);
 static bool fromJson(const core::json::Value&, std::vector<LevelEvent>&, std::string* error=nullptr);
};
}
