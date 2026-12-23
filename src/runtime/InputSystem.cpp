#include "runtime/InputSystem.h"
#include "runtime/Profiler.h"
#include "events/EventBus.h"
#ifndef IRRCRY_HAS_EVENTS
#define IRRCRY_HAS_EVENTS 1
#endif
#include "core/Json.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <set>
namespace irrcry::runtime {
InputSystem::PhysicalKey InputSystem::makeKey(InputDevice d,int c)noexcept{return(static_cast<PhysicalKey>(d)<<32u)|static_cast<std::uint32_t>(c);}
void InputSystem::bind(InputBinding b){if(b.action.empty())return;b.scale=std::isfinite(b.scale)?b.scale:1.0f;b.deadZone=std::clamp(std::isfinite(b.deadZone)?b.deadZone:0.15f,0.0f,0.99f);auto i=std::find_if(m_bindings.begin(),m_bindings.end(),[&](const auto&x){return x.action==b.action&&x.device==b.device&&x.code==b.code;});if(i==m_bindings.end())m_bindings.push_back(std::move(b));else *i=std::move(b);}
void InputSystem::unbindAction(const std::string&a){std::erase_if(m_bindings,[&](const auto&b){return b.action==a;});}
void InputSystem::clearBindings(){m_bindings.clear();}
void InputSystem::setButton(InputDevice d,int c,bool v){if(d==InputDevice::GamepadAxis)return;m_currentButtons[makeKey(d,c)]=v;if(d==InputDevice::GamepadButton&&v)m_detectedScheme="Gamepad";else if((d==InputDevice::Keyboard||d==InputDevice::MouseButton)&&v)m_detectedScheme="Keyboard&Mouse";}
void InputSystem::setAxis(int c,float v){m_currentAxes[c]=std::clamp(std::isfinite(v)?v:0.0f,-1.0f,1.0f);if(std::abs(v)>0.15f)m_detectedScheme="Gamepad";}
void InputSystem::focusLost()noexcept{for(auto&[k,v]:m_currentButtons){(void)k;v=false;}for(auto&[k,v]:m_currentAxes){(void)k;v=0;}}
void InputSystem::endFrame()noexcept{m_previousButtons=m_currentButtons;m_previousAxes=m_currentAxes;}
bool InputSystem::evaluate(const InputBinding&b,bool prev)const{if(b.controlScheme.size()&&b.controlScheme!=m_detectedScheme)return false;if(b.device==InputDevice::GamepadAxis){const auto& a=prev?m_previousAxes:m_currentAxes;auto i=a.find(b.code);return i!=a.end()&&std::abs(i->second)>b.deadZone;}const auto&a=prev?m_previousButtons:m_currentButtons;auto i=a.find(makeKey(b.device,b.code));return i!=a.end()&&i->second;}
bool InputSystem::down(const std::string&a)const{for(const auto&b:m_bindings)if(b.action==a&&evaluate(b,false))return true;return false;}
bool InputSystem::pressed(const std::string&a)const{return down(a)&&!std::any_of(m_bindings.begin(),m_bindings.end(),[&](const auto&b){return b.action==a&&evaluate(b,true);});}
bool InputSystem::released(const std::string&a)const{return !down(a)&&std::any_of(m_bindings.begin(),m_bindings.end(),[&](const auto&b){return b.action==a&&evaluate(b,true);});}
float InputSystem::axis(const std::string&a)const{float r=0;for(const auto&b:m_bindings)if(b.action==a){if(b.device==InputDevice::GamepadAxis){auto i=m_currentAxes.find(b.code);if(i!=m_currentAxes.end()&&std::abs(i->second)>b.deadZone)r+=i->second*b.scale;}else{auto i=m_currentButtons.find(makeKey(b.device,b.code));if(i!=m_currentButtons.end()&&i->second)r+=b.scale;}}return std::clamp(r,-1.0f,1.0f);}
InputValue InputSystem::process(InputValue v,const InputBinding&b){for(const auto&p:b.processors){switch(p.type){case InputProcessor::Deadzone:{auto apply=[&](float x){const float ax=std::abs(x);return ax<=p.a?0.0f:std::copysign((ax-p.a)/std::max(0.0001f,1.0f-p.a),x);};v.x=apply(v.x);v.y=apply(v.y);break;}case InputProcessor::Invert:v.x=-v.x;v.y=-v.y;break;case InputProcessor::Scale:v.x*=p.a;v.y*=p.a;break;case InputProcessor::Clamp:v.x=std::clamp(v.x,p.a,p.b);v.y=std::clamp(v.y,p.a,p.b);break;case InputProcessor::NormalizeVector2:{float l=std::sqrt(v.x*v.x+v.y*v.y);if(l>1){v.x/=l;v.y/=l;}break;}}}return v;}
bool InputSystem::addActionMap(InputActionMap m){if(m.name.empty()||m_maps.contains(m.name))return false;for(const auto&a:m.actions)if(a.name.empty())return false;for(auto&b:m.bindings)if(b.action.empty()||std::none_of(m.actions.begin(),m.actions.end(),[&](const auto&a){return a.name==b.action;}))return false;auto name=m.name;m_maps.emplace(name,std::move(m));if(m_activeMap.empty())m_activeMap=name;return true;}
bool InputSystem::setActiveMap(const std::string&n){if(!m_maps.contains(n))return false;if(m_activeMap!=n){m_activeMap=n;m_actionStates.clear();m_bindingStates.clear();}return true;}
bool InputSystem::defineAction(const std::string&m,InputActionDefinition a){auto i=m_maps.find(m);if(i==m_maps.end()||a.name.empty())return false;auto&v=i->second.actions;auto j=std::find_if(v.begin(),v.end(),[&](const auto&x){return x.name==a.name;});if(j==v.end())v.push_back(std::move(a));else *j=std::move(a);return true;}
bool InputSystem::addMapBinding(const std::string&m,InputBinding b){auto i=m_maps.find(m);if(i==m_maps.end()||std::none_of(i->second.actions.begin(),i->second.actions.end(),[&](const auto&a){return a.name==b.action;}))return false;b.deadZone=std::clamp(b.deadZone,0.0f,0.99f);i->second.bindings.push_back(std::move(b));return true;}
InputValue InputSystem::evaluateBindingValue(const InputBinding& b) const {
    InputValue contribution{};
    if (b.composite == InputComposite::Vector2WASD || b.composite == InputComposite::Vector2Dpad) {
        if (evaluate(b, false)) {
            if (b.part == "up") contribution.y -= b.scale;
            else if (b.part == "down") contribution.y += b.scale;
            else if (b.part == "left") contribution.x -= b.scale;
            else if (b.part == "right") contribution.x += b.scale;
        }
    } else if (b.composite == InputComposite::Axis1D) {
        if (evaluate(b, false)) {
            if (b.part == "negative") contribution.x -= std::abs(b.scale);
            else if (b.part == "positive") contribution.x += std::abs(b.scale);
        }
    } else if (b.device == InputDevice::GamepadAxis) {
        auto value = m_currentAxes.find(b.code);
        if (value != m_currentAxes.end() && std::abs(value->second) > b.deadZone)
            contribution.x = value->second * b.scale;
    } else if (evaluate(b, false)) {
        contribution.x = b.scale;
    }
    return process(contribution, b);
}

InputValue InputSystem::evaluateMapAction(const InputActionMap& map,const InputActionDefinition& action) const {
    InputValue out{};
    for (const auto& binding : map.bindings) {
        if (binding.action != action.name) continue;
        const auto contribution = evaluateBindingValue(binding);
        out.x = std::clamp(out.x + contribution.x, -1.0f, 1.0f);
        out.y = std::clamp(out.y + contribution.y, -1.0f, 1.0f);
    }
    if (action.type != InputActionType::Button) {
        const float length = std::sqrt(out.x*out.x + out.y*out.y);
        if (length > 1.0f) { out.x /= length; out.y /= length; }
    }
    return out;
}

void InputSystem::update(float dt) {
    Profiler::Scope profile(Profiler::global(), "Input.Update");
    dt = std::clamp(std::isfinite(dt) ? dt : 0.0f, 0.0f, 0.25f);
    auto mapIt = m_maps.find(m_activeMap);
    if (mapIt == m_maps.end()) {
        for (auto& [name, state] : m_actionStates) {
            (void)name;
            state.previous = state.value; state.value = {}; state.rawDown = false;
            state.pressed = false; state.released = state.down; state.down = false;
        }
        m_bindingStates.clear();
        return;
    }
    const auto& map = mapIt->second;
    for (const auto& action : map.actions) {
        auto& state = m_actionStates[action.name];
        const bool previousDown = state.down;
        const auto previousValue = state.value;
        state.previous = state.value; state.pressed = false; state.released = false;
        auto& bindingStates = m_bindingStates[action.name];
        if (bindingStates.size() != map.bindings.size()) bindingStates.resize(map.bindings.size());

        if (!action.enabled) {
            state.value = {}; state.rawDown = false; state.down = false;
            state.released = previousDown;
            std::fill(bindingStates.begin(), bindingStates.end(), BindingState{});
        } else {
            InputValue combined{};
            bool anyPhysical = false;
            bool anyActivated = false;
            for (std::size_t index = 0; index < map.bindings.size(); ++index) {
                const auto& binding = map.bindings[index];
                if (binding.action != action.name) continue;
                auto& bindingState = bindingStates[index];
                const InputValue contribution = evaluateBindingValue(binding);
                const bool physicalDown = std::abs(contribution.x) >= action.pressPoint ||
                                          std::abs(contribution.y) >= action.pressPoint;
                const bool wasDown = bindingState.rawDown;
                const float heldBeforeRelease = bindingState.held;
                const float threshold = std::max(0.01f, std::isfinite(binding.interactionTime)
                                                       ? binding.interactionTime : 0.35f);
                if (physicalDown) {
                    if (!wasDown) bindingState.held = 0.0f;
                    bindingState.held += dt;
                }
                bool activated = physicalDown;
                if (action.type == InputActionType::PassThrough) {
                    // PassThrough reports the raw value without interaction gating.
                    activated = physicalDown;
                } else {
                    switch (binding.interaction) {
                        case InputInteraction::Press: activated = physicalDown; break;
                        case InputInteraction::Release: activated = !physicalDown && wasDown; break;
                        case InputInteraction::Hold: activated = physicalDown && bindingState.held >= threshold; break;
                        case InputInteraction::Tap:
                            activated = !physicalDown && wasDown && heldBeforeRelease <= threshold;
                            break;
                        case InputInteraction::SlowTap:
                            activated = !physicalDown && wasDown && heldBeforeRelease >= threshold;
                            break;
                        case InputInteraction::MultiTap:
                            activated = false;
                            if (!physicalDown && wasDown) {
                                if (heldBeforeRelease <= threshold) {
                                    ++bindingState.tapCount;
                                    bindingState.tapElapsed = 0.0f;
                                    if (bindingState.tapCount >= 2) {
                                        activated = true;
                                        bindingState.tapCount = 0;
                                    }
                                } else {
                                    bindingState.tapCount = 0;
                                    bindingState.tapElapsed = 0.0f;
                                }
                            } else if (!physicalDown && !wasDown && bindingState.tapCount > 0) {
                                bindingState.tapElapsed += dt;
                                if (bindingState.tapElapsed > threshold * 2.0f) {
                                    bindingState.tapCount = 0;
                                    bindingState.tapElapsed = 0.0f;
                                }
                            }
                            break;
                    }
                }
                bindingState.rawDown = physicalDown;
                bindingState.active = activated;
                if (!physicalDown && wasDown) bindingState.held = 0.0f;
                anyPhysical = anyPhysical || physicalDown;
                anyActivated = anyActivated || activated;
                if (action.type == InputActionType::Button) {
                    if (activated) combined.x = 1.0f;
                } else if (activated) {
                    combined.x = std::clamp(combined.x + contribution.x, -1.0f, 1.0f);
                    combined.y = std::clamp(combined.y + contribution.y, -1.0f, 1.0f);
                }
            }
            if (action.type != InputActionType::Button) {
                const float length = std::sqrt(combined.x*combined.x + combined.y*combined.y);
                if (length > 1.0f) { combined.x /= length; combined.y /= length; }
            }
            state.value = combined;
            state.rawDown = anyPhysical;
            state.down = anyActivated;
            // ActionPressed/Released represent edge transitions; continuous
            // Value/PassThrough changes are reported separately via OnAxisChanged.
            state.pressed = state.down && !previousDown;
            state.released = !state.down && previousDown;
        }
#if IRRCRY_HAS_EVENTS
        if (m_eventBus != nullptr) {
            const auto actionId = events::hashEvent(action.name);
            const events::ActionEvent actionEvent{actionId, state.value.x};
            if (state.pressed) (void)m_eventBus->enqueue(events::OnActionPressed, actionEvent);
            if (state.released) (void)m_eventBus->enqueue(events::OnActionReleased, actionEvent);
            if (action.type != InputActionType::Button &&
                (std::abs(state.value.x - previousValue.x) > 0.0001f ||
                 std::abs(state.value.y - previousValue.y) > 0.0001f)) {
                const events::AxisEvent axisEvent{actionId, state.value.x, state.value.y};
                (void)m_eventBus->enqueue(events::OnAxisChanged, axisEvent);
            }
        }
#endif
    }
}

bool InputSystem::actionDown(const std::string&a)const{auto i=m_actionStates.find(a);return i!=m_actionStates.end()&&i->second.down;}bool InputSystem::actionPressed(const std::string&a)const{auto i=m_actionStates.find(a);return i!=m_actionStates.end()&&i->second.pressed;}bool InputSystem::actionReleased(const std::string&a)const{auto i=m_actionStates.find(a);return i!=m_actionStates.end()&&i->second.released;}InputValue InputSystem::value(const std::string&a)const{auto i=m_actionStates.find(a);return i==m_actionStates.end()?InputValue{}:i->second.value;}
bool InputSystem::applyBindingOverride(const std::string&m,const std::string&a,std::size_t n,InputBinding b){auto i=m_maps.find(m);if(i==m_maps.end()||b.action!=a)return false;std::size_t index=0;for(auto&x:i->second.bindings)if(x.action==a){if(index++==n){x=std::move(b);return true;}}return false;}
std::string InputSystem::exportOverridesJson()const{using namespace core::json;Value root(Value::Object{});Value::Array arr;for(const auto&[mn,m]:m_maps)for(const auto&b:m.bindings){Value v(Value::Object{});v["map"]=mn;v["action"]=b.action;v["device"]=static_cast<int>(b.device);v["code"]=b.code;v["scale"]=b.scale;v["deadZone"]=b.deadZone;v["part"]=b.part;v["scheme"]=b.controlScheme;v["composite"]=static_cast<int>(b.composite);v["interaction"]=static_cast<int>(b.interaction);v["interactionTime"]=b.interactionTime;Value::Array processors;for(const auto&p:b.processors){Value q(Value::Object{});q["type"]=static_cast<int>(p.type);q["a"]=p.a;q["b"]=p.b;processors.push_back(std::move(q));}v["processors"]=std::move(processors);arr.push_back(std::move(v));}root["bindingOverrides"]=std::move(arr);return dump(root,2);}
bool InputSystem::importOverridesJson(const std::string&j,std::string*e){try{using namespace core::json;auto root=Parser(j).parse();auto a=root.get("bindingOverrides");if(!a||!a->isArray())throw std::runtime_error("bindingOverrides array missing");for(const auto&vo:a->array()){std::string map,action,part,scheme;if(!asString(vo.get("map"),map)||!asString(vo.get("action"),action))throw std::runtime_error("invalid binding override");auto m=m_maps.find(map);if(m==m_maps.end())continue;std::uint32_t device{},code{};const auto*d=vo.get("device"),*c=vo.get("code");if(!asUInt(d,device)||!asUInt(c,code)||device>static_cast<unsigned>(InputDevice::GamepadAxis))throw std::runtime_error("invalid binding device/code");InputBinding b;b.action=action;b.device=static_cast<InputDevice>(device);b.code=static_cast<int>(code);if(const auto*s=vo.get("scale");s&&s->isNumber())b.scale=static_cast<float>(s->number());if(const auto*s=vo.get("deadZone");s&&s->isNumber())b.deadZone=std::clamp(static_cast<float>(s->number()),0.0f,0.99f);asString(vo.get("part"),part);asString(vo.get("scheme"),scheme);b.part=part;b.controlScheme=scheme;if(const auto*q=vo.get("composite");q&&q->isNumber())b.composite=static_cast<InputComposite>(std::clamp(static_cast<int>(q->number()),0,static_cast<int>(InputComposite::Axis1D)));if(const auto*q=vo.get("interaction");q&&q->isNumber())b.interaction=static_cast<InputInteraction>(std::clamp(static_cast<int>(q->number()),0,static_cast<int>(InputInteraction::SlowTap)));if(const auto*q=vo.get("interactionTime");q&&q->isNumber())b.interactionTime=std::clamp(static_cast<float>(q->number()),0.01f,10.0f);if(const auto*q=vo.get("processors");q&&q->isArray()){for(const auto&item:q->array()){if(!item.isObject())throw std::runtime_error("invalid processor override");ProcessorConfig config;if(const auto*t=item.get("type");t&&t->isNumber())config.type=static_cast<InputProcessor>(std::clamp(static_cast<int>(t->number()),0,static_cast<int>(InputProcessor::NormalizeVector2)));if(const auto* processorA=item.get("a");processorA&&processorA->isNumber())config.a=static_cast<float>(processorA->number());if(const auto*bv=item.get("b");bv&&bv->isNumber())config.b=static_cast<float>(bv->number());b.processors.push_back(config);}}if(!m->second.actions.empty()&&std::none_of(m->second.actions.begin(),m->second.actions.end(),[&](const auto&x){return x.name==action;}))throw std::runtime_error("override references unknown action");auto old=std::find_if(m->second.bindings.begin(),m->second.bindings.end(),[&](const auto&x){return x.action==action&&x.device==b.device&&x.code==b.code;});if(old!=m->second.bindings.end())*old=std::move(b);else m->second.bindings.push_back(std::move(b));}return true;}catch(const std::exception&x){if(e)*e=x.what();return false;}}

std::string InputSystem::serializeActionMapsJson()const{
 using namespace core::json;Value root(Value::Object{});root["schemaVersion"]=1;root["activeMap"]=m_activeMap;Value::Array maps;
 for(const auto&[name,map]:m_maps){Value m(Value::Object{});m["name"]=name;Value::Array actions;for(const auto&a:map.actions){Value x(Value::Object{});x["name"]=a.name;x["type"]=static_cast<int>(a.type);x["pressPoint"]=a.pressPoint;x["enabled"]=a.enabled;actions.push_back(std::move(x));}m["actions"]=std::move(actions);Value::Array bindings;for(const auto&b:map.bindings){Value x(Value::Object{});x["action"]=b.action;x["device"]=static_cast<int>(b.device);x["code"]=b.code;x["scale"]=b.scale;x["deadZone"]=b.deadZone;x["composite"]=static_cast<int>(b.composite);x["part"]=b.part;x["scheme"]=b.controlScheme;x["interaction"]=static_cast<int>(b.interaction);x["interactionTime"]=b.interactionTime;Value::Array ps;for(const auto&p:b.processors){Value q(Value::Object{});q["type"]=static_cast<int>(p.type);q["a"]=p.a;q["b"]=p.b;ps.push_back(std::move(q));}x["processors"]=std::move(ps);bindings.push_back(std::move(x));}m["bindings"]=std::move(bindings);maps.push_back(std::move(m));}
 root["maps"]=std::move(maps);return dump(root,2);
}
bool InputSystem::deserializeActionMapsJson(const std::string&json,std::string*error){
 try{using namespace core::json;auto root=Parser(json).parse();if(!root.isObject())throw std::runtime_error("input actions root must be an object");std::uint32_t version{};if(!asUInt(root.get("schemaVersion"),version)||version!=1)throw std::runtime_error("unsupported input action schemaVersion");auto ma=root.get("maps");if(!ma||!ma->isArray()||ma->array().size()>1024)throw std::runtime_error("maps must be an array with at most 1024 entries");std::map<std::string,InputActionMap,std::less<>> parsed;
 auto integer=[](const Value*v,int def=-1){if(!v||!v->isNumber()||std::floor(v->number())!=v->number()||v->number()<-2147483648.0||v->number()>2147483647.0)return def;return static_cast<int>(v->number());};auto number=[](const Value*v,float def){return v&&v->isNumber()&&std::isfinite(v->number())?static_cast<float>(v->number()):def;};
 for(const auto&mv:ma->array()){std::string name;if(!asString(mv.get("name"),name)||name.empty())throw std::runtime_error("action map name is required");InputActionMap map;map.name=name;auto aa=mv.get("actions");if(!aa||!aa->isArray())throw std::runtime_error("actions must be an array");std::set<std::string>actionNames;for(const auto&av:aa->array()){InputActionDefinition a;if(!asString(av.get("name"),a.name)||a.name.empty()||!actionNames.insert(a.name).second)throw std::runtime_error("invalid or duplicate action name");int type=integer(av.get("type"),0);if(type<0||type>static_cast<int>(InputActionType::PassThrough))throw std::runtime_error("invalid action type");a.type=static_cast<InputActionType>(type);a.pressPoint=std::clamp(number(av.get("pressPoint"),0.5f),0.001f,1.0f);if(auto e=av.get("enabled")){if(!e->isBool())throw std::runtime_error("action enabled must be boolean");a.enabled=e->boolean();}map.actions.push_back(std::move(a));}
 if(auto ba=mv.get("bindings")){if(!ba->isArray())throw std::runtime_error("bindings must be an array");for(const auto&bv:ba->array()){InputBinding b;if(!asString(bv.get("action"),b.action)||!actionNames.contains(b.action))throw std::runtime_error("binding references unknown action");int d=integer(bv.get("device"),0),c=integer(bv.get("code"),-1);if(d<0||d>static_cast<int>(InputDevice::GamepadAxis)||c<0)throw std::runtime_error("invalid binding device/code");b.device=static_cast<InputDevice>(d);b.code=c;b.scale=number(bv.get("scale"),1.0f);b.deadZone=std::clamp(number(bv.get("deadZone"),0.15f),0.0f,0.99f);b.composite=static_cast<InputComposite>(std::clamp(integer(bv.get("composite"),0),0,static_cast<int>(InputComposite::Axis1D)));b.interaction=static_cast<InputInteraction>(std::clamp(integer(bv.get("interaction"),0),0,static_cast<int>(InputInteraction::SlowTap)));b.interactionTime=std::clamp(number(bv.get("interactionTime"),0.35f),0.01f,10.0f);asString(bv.get("part"),b.part);asString(bv.get("scheme"),b.controlScheme);if(auto ps=bv.get("processors")){if(!ps->isArray())throw std::runtime_error("processors must be an array");for(const auto&pv:ps->array()){ProcessorConfig p;p.type=static_cast<InputProcessor>(std::clamp(integer(pv.get("type"),0),0,static_cast<int>(InputProcessor::NormalizeVector2)));p.a=number(pv.get("a"),0.15f);p.b=number(pv.get("b"),1.0f);b.processors.push_back(p);}}map.bindings.push_back(std::move(b));}}
 if(!parsed.emplace(name,std::move(map)).second)throw std::runtime_error("duplicate action map name");}
 std::string active;asString(root.get("activeMap"),active);if(!active.empty()&&!parsed.contains(active))throw std::runtime_error("activeMap references unknown map");m_maps=std::move(parsed);m_activeMap=active.empty()?(m_maps.empty()?std::string{}:m_maps.begin()->first):active;m_actionStates.clear();m_bindingStates.clear();return true;
 }catch(const std::exception&e){if(error)*error=e.what();return false;}
}
} // namespace irrcry::runtime
