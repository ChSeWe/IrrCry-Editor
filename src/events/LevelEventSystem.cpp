#include "events/LevelEventSystem.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace irrcry::events {
namespace {
std::mutex g_conditionMutex;
std::unordered_map<std::uint64_t, bool> g_flowGraphConditions;

bool near(float a, float b) noexcept { return std::abs(a - b) <= 1.0e-4f; }
bool near(const core::Vec3& a, const core::Vec3& b) noexcept {
    return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z);
}
float distance(const core::Vec3& a, const core::Vec3& b) noexcept {
    const float x=a.x-b.x, y=a.y-b.y, z=a.z-b.z;
    return std::sqrt(x*x+y*y+z*z);
}
std::uint64_t parseId(std::string_view text) noexcept {
    try { return text.empty() ? 0u : static_cast<std::uint64_t>(std::stoull(std::string(text))); }
    catch (...) { return 0u; }
}
}

void publishFlowGraphConditionPoint(std::uint64_t pointId, bool value) {
    if (pointId == 0) return;
    std::lock_guard lock(g_conditionMutex);
    g_flowGraphConditions.insert_or_assign(pointId, value);
}

bool readFlowGraphConditionPoint(std::uint64_t pointId, bool* hasValue) {
    std::lock_guard lock(g_conditionMutex);
    const auto it = g_flowGraphConditions.find(pointId);
    if (hasValue) *hasValue = it != g_flowGraphConditions.end();
    return it != g_flowGraphConditions.end() && it->second;
}

void clearFlowGraphConditionPoints() noexcept {
    std::lock_guard lock(g_conditionMutex);
    g_flowGraphConditions.clear();
}

std::string describeCondition(const EventCondition& c) {
    auto vectorText = [&]() {
        return "(" + std::to_string(c.vectorValue.x) + ", " +
            std::to_string(c.vectorValue.y) + ", " + std::to_string(c.vectorValue.z) + ")";
    };
    const std::string numberText = std::to_string(c.value);
    switch (c.source) {
    case ConditionSource::GameVariable: {
        const std::string subject = "Game variable '" + c.key + "'";
        switch (c.op) {
        case ConditionOp::Exists: return subject + " exists";
        case ConditionOp::NotExists: return subject + " does not exist";
        case ConditionOp::IsTrue: return subject + " is true";
        case ConditionOp::IsFalse: return subject + " is false";
        case ConditionOp::Contains: return subject + " contains '" + c.text + "'";
        case ConditionOp::Equal: return subject + " equals '" + (c.text.empty() ? numberText : c.text) + "'";
        case ConditionOp::NotEqual: return subject + " does not equal '" + (c.text.empty() ? numberText : c.text) + "'";
        case ConditionOp::Greater: return subject + " is greater than " + numberText;
        case ConditionOp::GreaterEqual: return subject + " is at least " + numberText;
        case ConditionOp::Less: return subject + " is less than " + numberText;
        case ConditionOp::LessEqual: return subject + " is at most " + numberText;
        default: break;
        }
        break;
    }
    case ConditionSource::Vector3: {
        const std::string subject = "Vector '" + c.key + "'";
        switch (c.op) {
        case ConditionOp::Exists: return subject + " is available";
        case ConditionOp::NotExists: return subject + " is not available";
        case ConditionOp::Equal: return subject + " equals " + vectorText();
        case ConditionOp::NotEqual: return subject + " does not equal " + vectorText();
        case ConditionOp::DistanceLess: return subject + " is within " + numberText + " units of " + vectorText();
        case ConditionOp::DistanceGreater: return subject + " is farther than " + numberText + " units from " + vectorText();
        default: break;
        }
        break;
    }
    case ConditionSource::Object: {
        const std::string subject = "Scene object #" + std::to_string(c.objectId ? c.objectId : parseId(c.key));
        switch (c.op) {
        case ConditionOp::Exists: case ConditionOp::IsTrue: return subject + " exists";
        case ConditionOp::NotExists: case ConditionOp::IsFalse: return subject + " does not exist";
        case ConditionOp::Equal: return subject + " is named '" + c.text + "'";
        case ConditionOp::NotEqual: return subject + " is not named '" + c.text + "'";
        case ConditionOp::Contains: return subject + " has a name containing '" + c.text + "'";
        default: break;
        }
        break;
    }
    case ConditionSource::FlowGraphPoint: {
        const std::string subject = "Flow Graph condition point #" +
            std::to_string(c.flowGraphPointId ? c.flowGraphPointId : parseId(c.key));
        switch (c.op) {
        case ConditionOp::Exists: return subject + " has been evaluated";
        case ConditionOp::NotExists: return subject + " has not been evaluated";
        case ConditionOp::IsTrue: return subject + " is true";
        case ConditionOp::IsFalse: return subject + " is false";
        case ConditionOp::Equal: return subject + " equals " + (c.value != 0.0 ? "true" : "false");
        case ConditionOp::NotEqual: return subject + " does not equal " + (c.value != 0.0 ? "true" : "false");
        default: break;
        }
        break;
    }
    }
    return "Invalid condition — choose a comparison supported by this value type";
}

bool LevelEventSystem::conditionsPass(const EventPage& page, const EventContext& context) {
    for (const auto& condition : page.conditions) {
        bool passed = false;
        switch (condition.source) {
        case ConditionSource::GameVariable: {
            if (condition.op == ConditionOp::Exists || condition.op == ConditionOp::NotExists) {
                const bool exists = context.variableExists && context.variableExists(condition.key);
                passed = condition.op == ConditionOp::Exists ? exists : !exists;
            } else if (condition.op == ConditionOp::IsTrue || condition.op == ConditionOp::IsFalse) {
                const bool b = context.boolean ? context.boolean(condition.key) : false;
                const double n = context.number ? context.number(condition.key) : 0.0;
                const std::string s = context.string ? context.string(condition.key) : std::string{};
                const bool truth = b || std::abs(n) > 1.0e-9 || !s.empty();
                passed = condition.op == ConditionOp::IsTrue ? truth : !truth;
            } else if (condition.op == ConditionOp::Contains) {
                const std::string s = context.string ? context.string(condition.key) : std::string{};
                passed = !condition.text.empty() && s.find(condition.text) != std::string::npos;
            } else if ((condition.op == ConditionOp::Equal || condition.op == ConditionOp::NotEqual) &&
                       !condition.text.empty() && context.string) {
                const bool equal = context.string(condition.key) == condition.text;
                passed = condition.op == ConditionOp::Equal ? equal : !equal;
            } else {
                const double n = context.number ? context.number(condition.key) : 0.0;
                switch (condition.op) {
                case ConditionOp::Equal: passed=std::abs(n-condition.value)<1.0e-6; break;
                case ConditionOp::NotEqual: passed=std::abs(n-condition.value)>=1.0e-6; break;
                case ConditionOp::Greater: passed=n>condition.value; break;
                case ConditionOp::GreaterEqual: passed=n>=condition.value; break;
                case ConditionOp::Less: passed=n<condition.value; break;
                case ConditionOp::LessEqual: passed=n<=condition.value; break;
                default: passed=false; break;
                }
            }
            break;
        }
        case ConditionSource::Vector3: {
            const auto v = context.vector3 ? context.vector3(condition.key) : std::nullopt;
            if (condition.op == ConditionOp::Exists || condition.op == ConditionOp::NotExists) {
                passed = condition.op == ConditionOp::Exists ? v.has_value() : !v.has_value();
                break;
            }
            if (!v) { passed=false; break; }
            switch (condition.op) {
            case ConditionOp::Equal: passed=near(*v, condition.vectorValue); break;
            case ConditionOp::NotEqual: passed=!near(*v, condition.vectorValue); break;
            case ConditionOp::DistanceLess: passed=static_cast<double>(distance(*v, condition.vectorValue)) < condition.value; break;
            case ConditionOp::DistanceGreater: passed=static_cast<double>(distance(*v, condition.vectorValue)) > condition.value; break;
            default: passed=false; break;
            }
            break;
        }
        case ConditionSource::Object: {
            const std::uint64_t id = condition.objectId ? condition.objectId : parseId(condition.key);
            const bool exists = id != 0 && context.objectExists && context.objectExists(id);
            switch (condition.op) {
            case ConditionOp::Exists: case ConditionOp::IsTrue: passed=exists; break;
            case ConditionOp::NotExists: case ConditionOp::IsFalse: passed=!exists; break;
            case ConditionOp::Equal: case ConditionOp::NotEqual: case ConditionOp::Contains: {
                const std::string name = exists && context.objectName ? context.objectName(id) : std::string{};
                const bool equal = name == condition.text;
                passed = condition.op == ConditionOp::Equal ? equal :
                         condition.op == ConditionOp::NotEqual ? !equal :
                         (!condition.text.empty() && name.find(condition.text) != std::string::npos);
                break;
            }
            default: passed=false; break;
            }
            break;
        }
        case ConditionSource::FlowGraphPoint: {
            const std::uint64_t id = condition.flowGraphPointId ? condition.flowGraphPointId : parseId(condition.key);
            bool value = false;
            bool available = false;
            if (context.flowGraphPoint) {
                const auto result = context.flowGraphPoint(id);
                available = result.has_value();
                value = result.value_or(false);
            } else {
                value=readFlowGraphConditionPoint(id,&available);
            }
            switch (condition.op) {
            case ConditionOp::Exists: passed=available; break;
            case ConditionOp::NotExists: passed=!available; break;
            case ConditionOp::IsTrue: case ConditionOp::Equal: passed=available && value == (condition.op==ConditionOp::IsTrue || condition.value!=0.0); break;
            case ConditionOp::IsFalse: case ConditionOp::NotEqual: passed=available && value != (condition.op==ConditionOp::IsFalse || condition.value!=0.0); break;
            default: passed=false; break;
            }
            break;
        }
        }
        if (!passed) return false;
    }
    return true;
}

const EventPage* LevelEventSystem::selectPage(const LevelEvent& event, const EventContext& context) {
    if (!event.enabled) return nullptr;
    for (auto page=event.pages.rbegin(); page!=event.pages.rend(); ++page)
        if (conditionsPass(*page, context)) return &*page;
    return nullptr;
}

std::vector<EventAction> LevelEventSystem::evaluate(const LevelEvent& event, const EventContext& context) {
    std::vector<EventAction> result;
    const auto* page=selectPage(event,context);
    if (!page) return result;
    result.reserve(page->commands.size());
    for (const auto& command : page->commands) result.push_back({command,event.id});
    return result;
}

core::json::Value LevelEventSystem::toJson(const std::vector<LevelEvent>& events) {
    using V=core::json::Value;
    V::Array serializedEvents;
    for (const auto& event : events) {
        V::Object eventObject{{"id",double(event.id)},{"name",event.name},{"trigger",int(event.trigger)},
                              {"entityId",double(event.entityId)},{"enabled",event.enabled}};
        V::Array pages;
        for (const auto& page : event.pages) {
            V::Object pageObject{{"parallel",page.parallel},{"autorun",page.autorun}};
            V::Array conditions;
            for (const auto& condition : page.conditions) {
                conditions.emplace_back(V::Object{
                    {"key",condition.key},{"op",int(condition.op)},{"value",condition.value},{"text",condition.text},
                    {"source",int(condition.source)},
                    {"vector",V::Array{condition.vectorValue.x,condition.vectorValue.y,condition.vectorValue.z}},
                    {"objectId",double(condition.objectId)},
                    {"flowGraphPointId",double(condition.flowGraphPointId)}});
            }
            pageObject["conditions"]=std::move(conditions);
            V::Array commands;
            for (const auto& command : page.commands) {
                commands.emplace_back(V::Object{{"type",int(command.type)},{"target",command.target},
                    {"name",command.name},{"x",command.x},{"y",command.y},{"z",command.z},
                    {"value",command.value},{"text",command.text}});
            }
            pageObject["commands"]=std::move(commands);
            pages.emplace_back(std::move(pageObject));
        }
        eventObject["pages"]=std::move(pages);
        serializedEvents.emplace_back(std::move(eventObject));
    }
    return serializedEvents;
}

bool LevelEventSystem::fromJson(const core::json::Value& value, std::vector<LevelEvent>& output, std::string* error) {
    if (!value.isArray()) { if(error)*error="level events must be an array"; return false; }
    std::vector<LevelEvent> parsed;
    auto number=[](const core::json::Value* node,double fallback=0.0){return node&&node->isNumber()?node->number():fallback;};
    auto string=[](const core::json::Value* node){return node&&node->isString()?node->string():std::string{};};
    for (const auto& eventNode : value.array()) {
        if (!eventNode.isObject()) { if(error)*error="event must be an object"; return false; }
        LevelEvent event;
        event.id=static_cast<std::uint64_t>(number(eventNode.get("id")));
        event.name=string(eventNode.get("name"));
        event.trigger=static_cast<EventTrigger>(std::clamp(int(number(eventNode.get("trigger"))),0,int(EventTrigger::Parallel)));
        event.entityId=static_cast<std::uint64_t>(number(eventNode.get("entityId")));
        event.enabled=!eventNode.get("enabled")||!eventNode.get("enabled")->isBool()||eventNode.get("enabled")->boolean();
        if (const auto* pages=eventNode.get("pages"); pages && pages->isArray()) {
            for (const auto& pageNode : pages->array()) {
                EventPage page;
                page.parallel=pageNode.get("parallel")&&pageNode.get("parallel")->isBool()&&pageNode.get("parallel")->boolean();
                page.autorun=pageNode.get("autorun")&&pageNode.get("autorun")->isBool()&&pageNode.get("autorun")->boolean();
                if (const auto* conditions=pageNode.get("conditions"); conditions&&conditions->isArray()) {
                    for (const auto& conditionNode : conditions->array()) {
                        EventCondition condition;
                        condition.key=string(conditionNode.get("key"));
                        condition.op=static_cast<ConditionOp>(std::clamp(int(number(conditionNode.get("op"))),0,int(ConditionOp::Contains)));
                        condition.value=number(conditionNode.get("value"));
                        condition.text=string(conditionNode.get("text"));
                        condition.source=static_cast<ConditionSource>(std::clamp(int(number(conditionNode.get("source"))),0,int(ConditionSource::FlowGraphPoint)));
                        if (const auto* vector=conditionNode.get("vector"); vector&&vector->isArray()&&vector->array().size()==3 &&
                            vector->array()[0].isNumber()&&vector->array()[1].isNumber()&&vector->array()[2].isNumber()) {
                            condition.vectorValue={float(vector->array()[0].number()),float(vector->array()[1].number()),float(vector->array()[2].number())};
                        }
                        condition.objectId=static_cast<std::uint64_t>(number(conditionNode.get("objectId")));
                        condition.flowGraphPointId=static_cast<std::uint64_t>(number(conditionNode.get("flowGraphPointId")));
                        page.conditions.push_back(std::move(condition));
                    }
                }
                if (const auto* commands=pageNode.get("commands"); commands&&commands->isArray()) {
                    for (const auto& commandNode : commands->array()) {
                        EventCommandData command;
                        command.type=static_cast<EventCommand>(std::clamp(int(number(commandNode.get("type"))),0,int(EventCommand::Message)));
                        command.target=string(commandNode.get("target"));command.name=string(commandNode.get("name"));
                        command.x=number(commandNode.get("x"));command.y=number(commandNode.get("y"));command.z=number(commandNode.get("z"));
                        command.value=number(commandNode.get("value"));command.text=string(commandNode.get("text"));
                        page.commands.push_back(std::move(command));
                    }
                }
                event.pages.push_back(std::move(page));
            }
        }
        parsed.push_back(std::move(event));
    }
    output=std::move(parsed);
    if(error) error->clear();
    return true;
}
} // namespace irrcry::events
