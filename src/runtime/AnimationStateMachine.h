#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::runtime {

struct AnimationClip final { std::string name; float durationSec{1.0f}; bool looping{true}; };
struct AnimationTransition final {
    std::string from;
    std::string to;
    std::string boolParameter;
    bool expectedValue{true};
    std::string triggerParameter;
    float fadeDurationSec{0.15f};
    bool hasExitTime{false};
    float exitTimeNormalized{0.0f};
    int priority{0};
    bool canInterrupt{false};
    std::string floatParameter;
    float floatThreshold{0.0f};
    bool floatGreaterThan{true};
    std::string intParameter;
    std::int64_t intExpectedValue{0};
};

/** Deterministic animator state machine with transition conditions and cross-fades. */
class AnimationStateMachine final {
public:
    using StateChangedCallback = std::function<void(const std::string& previous,const std::string& current)>;

    bool addClip(AnimationClip clip);
    bool removeClip(const std::string& state);
    bool addTransition(AnimationTransition transition);
    bool play(const std::string& state,bool restart=true);
    bool crossFadeTo(const std::string& state,float durationSec,bool restart=true);
    bool seekCurrent(float timeSec) noexcept;
    void setBool(std::string name,bool value);
    void setFloat(std::string name,float value);
    void setInt(std::string name,std::int64_t value);
    void setTrigger(std::string name);
    void resetTrigger(const std::string& name);
    void resetAllTriggers() noexcept;
    void setStateChangedCallback(StateChangedCallback callback){m_stateChanged=std::move(callback);}
    void update(float deltaSec);

    [[nodiscard]] const std::string& currentState()const noexcept{return m_currentState;}
    [[nodiscard]] const std::string& previousState()const noexcept{return m_previousState;}
    [[nodiscard]] float timeInState()const noexcept{return m_timeSec;}
    [[nodiscard]] float normalizedTime()const noexcept;
    [[nodiscard]] bool finished()const noexcept{return m_finished;}
    [[nodiscard]] bool transitioning()const noexcept{return !m_previousState.empty()&&m_fadeDurationSec>0.0f&&m_fadeElapsedSec<m_fadeDurationSec;}
    [[nodiscard]] float transitionWeight()const noexcept;
    [[nodiscard]] float previousNormalizedTime()const noexcept;
    [[nodiscard]] bool hasClip(const std::string& state)const;
    [[nodiscard]] bool boolValue(const std::string& name,bool fallback=false)const;
    [[nodiscard]] float floatValue(const std::string& name,float fallback=0.0f)const;
    [[nodiscard]] std::int64_t intValue(const std::string& name,std::int64_t fallback=0)const;

private:
    bool transitionConditionMet(const AnimationTransition& transition)const;
    bool beginTransition(const std::string& state,float durationSec,bool restart);
    static void advanceTime(float& time,const AnimationClip& clip,float deltaSec,bool& finished);

    std::unordered_map<std::string,AnimationClip> m_clips;
    std::vector<AnimationTransition> m_transitions;
    std::unordered_map<std::string,bool> m_bools;
    std::unordered_map<std::string,float> m_floats;
    std::unordered_map<std::string,std::int64_t> m_ints;
    std::unordered_map<std::string,bool> m_triggers;
    std::string m_currentState;
    std::string m_previousState;
    float m_timeSec{0.0f};
    float m_previousTimeSec{0.0f};
    float m_fadeElapsedSec{0.0f};
    float m_fadeDurationSec{0.0f};
    bool m_finished{false};
    StateChangedCallback m_stateChanged;
};

} // namespace irrcry::runtime
