#pragma once
#include "core/Json.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace irrcry::events {
enum class EventTrigger : std::uint8_t { Auto=0, Interact, EnterArea, ExitArea, Collision, Animation, Signal, Parallel };
enum class EventCommand : std::uint8_t { SetVariable=0, Branch, Wait, PlayAnimation, StopAnimation, SetTransform, SetVisibility, SetTile, SpawnEntity, DestroyEntity, PlayAudio, EmitSignal, CallEvent, ChangeLevel, Camera, Message };
enum class ConditionOp : std::uint8_t { Equal=0, NotEqual, Greater, GreaterEqual, Less, LessEqual, IsTrue, IsFalse };
struct EventCondition { std::string key; ConditionOp op{ConditionOp::IsTrue}; double value{}; std::string text; };
struct EventCommandData { EventCommand type{EventCommand::Message}; std::string target; std::string name; double x{},y{},z{},value{}; std::string text; };
struct EventPage { std::vector<EventCondition> conditions; std::vector<EventCommandData> commands; bool parallel{}; bool autorun{}; };
struct LevelEvent { std::uint64_t id{}; std::string name; EventTrigger trigger{EventTrigger::Interact}; std::uint64_t entityId{}; bool enabled{true}; std::vector<EventPage> pages; };
struct EventContext { std::uint64_t entityId{}; std::string trigger; std::function<double(std::string_view)> number; std::function<bool(std::string_view)> boolean; };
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
