#include "events/LevelEventSystem.h"

#include <cassert>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>

using namespace irrcry;
using namespace irrcry::events;

int main() {
    EventContext context;
    std::unordered_map<std::string, double> numbers{{"health", 75.0}};
    std::unordered_map<std::string, bool> booleans{{"door.open", true}};
    std::unordered_map<std::string, std::string> strings{{"quest.state", "bridge-repaired"}};
    context.variableExists = [&](std::string_view key) { const std::string name(key); return numbers.contains(name) || booleans.contains(name) || strings.contains(name); };
    context.number = [&](std::string_view key) { auto i=numbers.find(std::string(key)); return i==numbers.end()?0.0:i->second; };
    context.boolean = [&](std::string_view key) { auto i=booleans.find(std::string(key)); return i!=booleans.end()&&i->second; };
    context.string = [&](std::string_view key) { auto i=strings.find(std::string(key)); return i==strings.end()?std::string{}:i->second; };
    context.vector3 = [](std::string_view key)->std::optional<core::Vec3> {
        if (key == "player.position") return core::Vec3{3.0f, 4.0f, 0.0f};
        return std::nullopt;
    };
    context.objectExists = [](std::uint64_t id) { return id == 42; };
    context.objectName = [](std::uint64_t id) { return id == 42 ? std::string("Main Gate") : std::string{}; };

    EventPage page;
    EventCondition health; health.key="health"; health.op=ConditionOp::GreaterEqual; health.value=70;
    EventCondition gate; gate.key="door.open"; gate.op=ConditionOp::IsTrue;
    EventCondition quest; quest.key="quest.state"; quest.op=ConditionOp::Contains; quest.text="repaired";
    EventCondition position; position.key="player.position"; position.source=ConditionSource::Vector3;
    position.op=ConditionOp::DistanceLess; position.vectorValue={0,0,0}; position.value=6.0;
    EventCondition missingVector; missingVector.key="missing.position"; missingVector.source=ConditionSource::Vector3;
    missingVector.op=ConditionOp::Exists;
    EventCondition object; object.source=ConditionSource::Object; object.objectId=42; object.op=ConditionOp::Contains; object.text="Gate";
    page.conditions={health,gate,quest,position,object};
    assert(LevelEventSystem::conditionsPass(page, context));
    EventPage variableExists; EventCondition hasVariable; hasVariable.key="health"; hasVariable.op=ConditionOp::Exists;
    EventCondition noVariable; noVariable.key="missing"; noVariable.op=ConditionOp::NotExists;
    variableExists.conditions={hasVariable,noVariable};
    assert(LevelEventSystem::conditionsPass(variableExists, context));
    EventPage vectorExists; EventCondition hasVector; hasVector.key="player.position"; hasVector.source=ConditionSource::Vector3; hasVector.op=ConditionOp::Exists;
    vectorExists.conditions.push_back(hasVector);
    assert(LevelEventSystem::conditionsPass(vectorExists, context));
    vectorExists.conditions[0].key="missing.position"; vectorExists.conditions[0].op=ConditionOp::NotExists;
    assert(LevelEventSystem::conditionsPass(vectorExists, context));
    page.conditions.push_back(missingVector);
    assert(!LevelEventSystem::conditionsPass(page, context));

    EventPage objectExists; objectExists.conditions.push_back(EventCondition{"42",ConditionOp::Exists});
    objectExists.conditions[0].source=ConditionSource::Object;
    assert(LevelEventSystem::conditionsPass(objectExists, context));
    objectExists.conditions[0].op=ConditionOp::NotExists;
    assert(!LevelEventSystem::conditionsPass(objectExists, context));

    clearFlowGraphConditionPoints();
    publishFlowGraphConditionPoint(9001, true);
    EventPage graphTrue; EventCondition graph; graph.source=ConditionSource::FlowGraphPoint;
    graph.flowGraphPointId=9001; graph.op=ConditionOp::IsTrue; graphTrue.conditions.push_back(graph);
    assert(LevelEventSystem::conditionsPass(graphTrue, context));
    graphTrue.conditions[0].op=ConditionOp::IsFalse;
    assert(!LevelEventSystem::conditionsPass(graphTrue, context));
    graphTrue.conditions[0].op=ConditionOp::Exists;
    assert(LevelEventSystem::conditionsPass(graphTrue, context));
    graphTrue.conditions[0].flowGraphPointId=123456;
    assert(!LevelEventSystem::conditionsPass(graphTrue, context));
    clearFlowGraphConditionPoints();

    // Extended conditions must survive a JSON round trip.
    LevelEvent event; event.id=17; event.name="Readable conditions";
    EventPage persisted; persisted.conditions={health,position,object,graph}; event.pages.push_back(persisted);
    const auto json=LevelEventSystem::toJson({event});
    std::vector<LevelEvent> restored;
    std::string error;
    assert(LevelEventSystem::fromJson(json, restored, &error));
    assert(restored.size()==1 && restored[0].pages.size()==1);
    const auto& conditions=restored[0].pages[0].conditions;
    assert(conditions.size()==4);
    assert(conditions[1].source==ConditionSource::Vector3 && conditions[1].vectorValue==position.vectorValue);
    assert(conditions[2].source==ConditionSource::Object && conditions[2].objectId==42);
    assert(conditions[3].source==ConditionSource::FlowGraphPoint && conditions[3].flowGraphPointId==9001);

    // Old event documents with only key/op/value/text remain readable.
    core::json::Value::Object legacyCondition{{"key","health"},{"op",int(ConditionOp::Greater)},{"value",20.0},{"text",""}};
    core::json::Value::Object legacyPage{{"conditions",core::json::Value::Array{core::json::Value{legacyCondition}}}};
    core::json::Value::Object legacyEvent{{"id",double(2)},{"name","legacy"},{"pages",core::json::Value::Array{core::json::Value{legacyPage}}}};
    std::vector<LevelEvent> legacy;
    assert(LevelEventSystem::fromJson(core::json::Value::Array{core::json::Value{legacyEvent}},legacy,&error));
    assert(legacy.size()==1 && legacy[0].pages[0].conditions[0].source==ConditionSource::GameVariable);
    assert(LevelEventSystem::conditionsPass(legacy[0].pages[0], context));

    assert(describeCondition(health).find("Game variable 'health'") != std::string::npos);
    assert(describeCondition(position).find("player.position") != std::string::npos);
    return 0;
}
