#include "runtime/AnimationStateMachine.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <cmath>

namespace irrcry::runtime {

bool AnimationStateMachine::addClip(AnimationClip clip){if(clip.name.empty()||!std::isfinite(clip.durationSec)||clip.durationSec<=0||clip.durationSec>86400)return false;const auto name=clip.name;m_clips.insert_or_assign(name,std::move(clip));if(m_currentState.empty())play(name);return true;}
bool AnimationStateMachine::removeClip(const std::string&state){if(!m_clips.erase(state))return false;m_transitions.erase(std::remove_if(m_transitions.begin(),m_transitions.end(),[&](const auto&t){return t.from==state||t.to==state;}),m_transitions.end());if(m_currentState==state){m_currentState.clear();m_previousState.clear();m_timeSec=0;m_fadeDurationSec=0;m_finished=false;}if(m_previousState==state)m_previousState.clear();return true;}
bool AnimationStateMachine::addTransition(AnimationTransition t){if(!hasClip(t.from)||!hasClip(t.to)||t.from==t.to||!std::isfinite(t.fadeDurationSec)||t.fadeDurationSec<0||!std::isfinite(t.exitTimeNormalized)||t.exitTimeNormalized<0||t.exitTimeNormalized>1)return false;const unsigned conditions=unsigned(!t.boolParameter.empty())+unsigned(!t.triggerParameter.empty())+unsigned(!t.floatParameter.empty())+unsigned(!t.intParameter.empty());if(conditions>1 || (conditions==0 && !t.hasExitTime))return false;if(!std::isfinite(t.floatThreshold))return false;m_transitions.push_back(std::move(t));std::stable_sort(m_transitions.begin(),m_transitions.end(),[](const auto&a,const auto&b){return a.priority>b.priority;});return true;}
bool AnimationStateMachine::beginTransition(const std::string&state,float duration,bool restart){if(!hasClip(state)||!std::isfinite(duration)||duration<0)return false;if(state==m_currentState&&!restart)return true;const std::string old=m_currentState;if(!old.empty()&&duration>0){m_previousState=old;m_previousTimeSec=m_timeSec;m_fadeDurationSec=duration;m_fadeElapsedSec=0;}else{m_previousState.clear();m_previousTimeSec=0;m_fadeDurationSec=0;m_fadeElapsedSec=0;}m_currentState=state;if(restart||old!=state){m_timeSec=0;m_finished=false;}if(m_stateChanged&&old!=state){try{m_stateChanged(old,state);}catch(...){/* User callbacks must not unwind through the animation tick. */}}return true;}
bool AnimationStateMachine::play(const std::string&state,bool restart){return beginTransition(state,0.0f,restart);}
bool AnimationStateMachine::crossFadeTo(const std::string&state,float duration,bool restart){return beginTransition(state,duration,restart);}
bool AnimationStateMachine::seekCurrent(float timeSec) noexcept {
    if (!std::isfinite(timeSec)) return false;
    const auto clip = m_clips.find(m_currentState);
    if (clip == m_clips.end() || clip->second.durationSec <= 0.0f) return false;
    if (clip->second.looping) {
        m_timeSec = std::fmod(std::max(0.0f, timeSec), clip->second.durationSec);
        if (m_timeSec < 0.0f) m_timeSec += clip->second.durationSec;
        m_finished = false;
    } else {
        m_timeSec = std::clamp(timeSec, 0.0f, clip->second.durationSec);
        m_finished = m_timeSec >= clip->second.durationSec;
    }
    m_previousState.clear();
    m_previousTimeSec = 0.0f;
    m_fadeElapsedSec = 0.0f;
    m_fadeDurationSec = 0.0f;
    return true;
}
void AnimationStateMachine::setBool(std::string n,bool v){if(!n.empty())m_bools.insert_or_assign(std::move(n),v);}
void AnimationStateMachine::setFloat(std::string n,float v){if(!n.empty()&&std::isfinite(v))m_floats.insert_or_assign(std::move(n),v);}
void AnimationStateMachine::setInt(std::string n,std::int64_t v){if(!n.empty())m_ints.insert_or_assign(std::move(n),v);}
void AnimationStateMachine::setTrigger(std::string n){if(!n.empty())m_triggers.insert_or_assign(std::move(n),true);}
void AnimationStateMachine::resetTrigger(const std::string&n){auto i=m_triggers.find(n);if(i!=m_triggers.end())i->second=false;}
void AnimationStateMachine::resetAllTriggers()noexcept{for(auto&[name,value]:m_triggers){(void)name;value=false;}}
bool AnimationStateMachine::transitionConditionMet(const AnimationTransition&t)const{if(!t.boolParameter.empty())return boolValue(t.boolParameter,false)==t.expectedValue;if(!t.triggerParameter.empty())return boolValue(t.triggerParameter,false);if(!t.floatParameter.empty()){const float v=floatValue(t.floatParameter,0);return t.floatGreaterThan?v>=t.floatThreshold:v<=t.floatThreshold;}if(!t.intParameter.empty())return intValue(t.intParameter,0)==t.intExpectedValue;return t.hasExitTime;}
void AnimationStateMachine::advanceTime(float&time,const AnimationClip&clip,float dt,bool&finished){if(dt<=0)return;time+=dt;if(clip.looping){if(time>=clip.durationSec)time=std::fmod(time,clip.durationSec);}else if(time>=clip.durationSec){time=clip.durationSec;finished=true;}}
void AnimationStateMachine::update(float dt){Profiler::Scope profile(Profiler::global(),"Animation.StateMachine");if(m_currentState.empty()||!std::isfinite(dt)||dt<=0)return;dt=std::min(dt,0.25f);const auto current=m_clips.find(m_currentState);if(current==m_clips.end())return;
    if(m_previousState.empty()||!transitioning()||std::any_of(m_transitions.begin(),m_transitions.end(),[&](const auto&t){return t.from==m_currentState&&t.canInterrupt;})){
        const float normalized=normalizedTime();
        const float endNormalized=(m_timeSec+dt)/current->second.durationSec;
        for(const auto&t:m_transitions){
            if(t.from!=m_currentState)continue;
            // Evaluate the time interval, not only the wrapped phase at the next
            // tick. This preserves exit-time transitions when a looping clip
            // crosses its end between frames.
            if(t.hasExitTime && normalized+1.0e-6f<t.exitTimeNormalized && endNormalized+1.0e-6f<t.exitTimeNormalized)continue;
            if(!transitionConditionMet(t))continue;
            if(beginTransition(t.to,t.fadeDurationSec,true)){if(!t.triggerParameter.empty())resetTrigger(t.triggerParameter);break;}
        }
    }
    auto active=m_clips.find(m_currentState);if(active==m_clips.end())return;advanceTime(m_timeSec,active->second,dt,m_finished);
    if(!m_previousState.empty()){auto previous=m_clips.find(m_previousState);if(previous!=m_clips.end()){bool oldFinished=false;advanceTime(m_previousTimeSec,previous->second,dt,oldFinished);}m_fadeElapsedSec=std::min(m_fadeDurationSec,m_fadeElapsedSec+dt);if(m_fadeElapsedSec>=m_fadeDurationSec){m_previousState.clear();m_previousTimeSec=0;m_fadeDurationSec=0;m_fadeElapsedSec=0;}}
}
float AnimationStateMachine::normalizedTime()const noexcept{const auto i=m_clips.find(m_currentState);if(i==m_clips.end()||i->second.durationSec<=0)return 0;return std::clamp(m_timeSec/i->second.durationSec,0.0f,1.0f);}
float AnimationStateMachine::previousNormalizedTime()const noexcept{const auto i=m_clips.find(m_previousState);if(i==m_clips.end()||i->second.durationSec<=0)return 0;return std::clamp(m_previousTimeSec/i->second.durationSec,0.0f,1.0f);}
float AnimationStateMachine::transitionWeight()const noexcept{return transitioning()?std::clamp(m_fadeElapsedSec/std::max(m_fadeDurationSec,1.0e-6f),0.0f,1.0f):1.0f;}
bool AnimationStateMachine::hasClip(const std::string&s)const{return m_clips.find(s)!=m_clips.end();}
bool AnimationStateMachine::boolValue(const std::string&n,bool fallback)const{const auto i=m_bools.find(n);if(i!=m_bools.end())return i->second;const auto t=m_triggers.find(n);return t!=m_triggers.end()?t->second:fallback;}
float AnimationStateMachine::floatValue(const std::string&n,float fallback)const{const auto i=m_floats.find(n);return i==m_floats.end()?fallback:i->second;}
std::int64_t AnimationStateMachine::intValue(const std::string&n,std::int64_t fallback)const{const auto i=m_ints.find(n);return i==m_ints.end()?fallback:i->second;}

} // namespace irrcry::runtime
