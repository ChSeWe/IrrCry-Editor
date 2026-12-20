#include "events/LevelEventRuntime.h"
#include <cassert>
#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>
using namespace irrcry::events;
int main() {
    std::unordered_map<std::string,double> numbers{{"score", 3.0}};
    std::unordered_map<std::string,bool> flags{{"door", true}};
    std::vector<std::string> calls;
    EventHost host;
    host.getNumber=[&](std::string_view k){auto i=numbers.find(std::string(k));return i==numbers.end()?0.0:i->second;};
    host.getBoolean=[&](std::string_view k){auto i=flags.find(std::string(k));return i!=flags.end()&&i->second;};
    host.setNumber=[&](std::string_view k,double v){numbers[std::string(k)]=v;};
    host.setBoolean=[&](std::string_view k,bool v){flags[std::string(k)]=v;};
    host.execute=[&](const EventCommandData& c,std::uint64_t entity){calls.push_back(c.name+":"+std::to_string(entity));return true;};
    LevelEvent e; e.id=10; e.name="door"; e.trigger=EventTrigger::Interact; e.entityId=44;
    EventPage page;
    EventCommandData set; set.type=EventCommand::SetVariable; set.name="score"; set.value=8;
    EventCommandData wait; wait.type=EventCommand::Wait; wait.value=0.5;
    EventCommandData animate; animate.type=EventCommand::PlayAnimation; animate.name="open";
    page.commands={set,wait,animate}; e.pages.push_back(page);
    LevelEventRuntime runtime(host); runtime.setEvents({e});
    assert(runtime.trigger("Interact",44)==1);
    runtime.tick(0.1); assert(numbers["score"]==8); assert(calls.empty());
    runtime.tick(0.25); assert(calls.empty());
    runtime.tick(0.3); assert(calls.size()==1 && calls[0]=="open:44");
    runtime.tick(0.0); assert(runtime.activeCount()==0);

    LevelEvent autoEvent=e; autoEvent.id=11; autoEvent.entityId=0; autoEvent.trigger=EventTrigger::Auto;
    runtime.setEvents({autoEvent}); assert(runtime.trigger("Interact",44)==0);
    assert(runtime.trigger("Auto",44)==1);
    runtime.stopAll(); assert(runtime.activeCount()==0);

    EventCommandData boolSet; boolSet.type=EventCommand::SetVariable; boolSet.name="opened"; boolSet.text="true";
    EventPage boolPage; boolPage.commands.push_back(boolSet);
    EventCommandData branch; branch.type=EventCommand::Branch; branch.name="door"; branch.text="IsTrue";
    EventCommandData branchAction; branchAction.type=EventCommand::Message; branchAction.text="branch passed";
    boolPage.commands.push_back(branch); boolPage.commands.push_back(branchAction);
    EventCommandData call; call.type=EventCommand::CallEvent; call.target="22";
    boolPage.commands.push_back(call);
    LevelEvent caller; caller.id=21; caller.trigger=EventTrigger::Interact; caller.pages.push_back(boolPage);
    EventCommandData calledAction; calledAction.type=EventCommand::Message; calledAction.text="called";
    EventPage calledPage; calledPage.commands.push_back(calledAction);
    LevelEvent callee; callee.id=22; callee.trigger=EventTrigger::Auto; callee.pages.push_back(calledPage);
    int messages=0; host.showMessage=[&](std::string_view){++messages;};
    LevelEventRuntime runtime2(host); runtime2.setEvents({caller,callee}); assert(runtime2.trigger("Interact",0)==1);
    runtime2.tick(0.016); runtime2.tick(0.016); runtime2.tick(0.016); runtime2.tick(0.016); runtime2.tick(0.016);
    assert(flags["opened"]); assert(messages==2);
    runtime2.stopAll();
    return 0;
}
