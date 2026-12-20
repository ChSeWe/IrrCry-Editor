#pragma once

#include "core/Types.h"
#include "runtime/AnimationStateMachine.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <filesystem>
#include <unordered_map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::runtime::animation {

struct Bone final { std::string name; std::int32_t parent{-1}; core::Vec3 bindTranslation{}; core::Quat bindRotation{}; core::Vec3 bindScale{1.0f,1.0f,1.0f}; };
struct Skeleton final { std::vector<Bone> bones; [[nodiscard]] bool validate(std::string* error=nullptr)const; [[nodiscard]] std::int32_t findBone(std::string_view name)const noexcept; };
struct BoneTransform final { core::Vec3 translation{}; core::Quat rotation{}; core::Vec3 scale{1.0f,1.0f,1.0f}; };
struct Pose final { std::vector<BoneTransform> local; };
struct RetargetRule final { std::string sourceBone; std::string targetBone; float translationScale{1.0f}; float weight{1.0f}; bool copyTranslation{true}; bool copyRotation{true}; bool copyScale{false}; };
struct RetargetProfile final { std::vector<RetargetRule> rules; };

// Authored skeletal clip data is independent of the renderer and imported file format.
enum class KeyInterpolation : std::uint8_t { Step=0, Linear, Smooth, CubicHermite };
struct VectorKeyframe final { float timeSec{}; core::Vec3 value{}; core::Vec3 tangentIn{}; core::Vec3 tangentOut{}; KeyInterpolation interpolation{KeyInterpolation::Linear}; };
struct RotationKeyframe final { float timeSec{}; core::Quat value{}; KeyInterpolation interpolation{KeyInterpolation::Linear}; };
struct BoneAnimationTrack final { std::uint32_t boneIndex{}; std::vector<VectorKeyframe> translations; std::vector<RotationKeyframe> rotations; std::vector<VectorKeyframe> scales; };
struct AnimationEventMarker final { float timeSec{}; std::string name; std::string payload; };
struct AnimationClipData final { std::string name; float durationSec{1.0f}; bool looping{true}; std::vector<BoneAnimationTrack> tracks; std::vector<AnimationEventMarker> events; };
struct AnimationLayer final { Pose pose; float weight{1.0f}; bool additive{false}; std::vector<float> boneMask; Pose referencePose; };
struct Blend1DInput final { float threshold{}; const Pose* pose{}; };

[[nodiscard]] bool retargetPose(const Skeleton& sourceSkeleton,const Pose& sourcePose,
                                const Skeleton& targetSkeleton,Pose& targetPose,
                                const RetargetProfile& profile,std::string* error=nullptr);
[[nodiscard]] bool blendPoses(const Pose& a,const Pose& b,float weight,Pose& output);
[[nodiscard]] bool sampleClip(const Skeleton& skeleton,const AnimationClipData& clip,float timeSec,Pose& output,std::string* error=nullptr);
[[nodiscard]] bool blendAnimationLayers(const Pose& base,std::span<const AnimationLayer> layers,Pose& output,std::string* error=nullptr);
[[nodiscard]] bool blendPoses1D(std::span<const Blend1DInput> inputs,float value,Pose& output,std::string* error=nullptr);
[[nodiscard]] std::string serializeClipJson(const AnimationClipData& clip);
[[nodiscard]] bool parseClipJson(std::string_view source, AnimationClipData& output, std::string* error=nullptr);
[[nodiscard]] bool saveClipJson(const std::filesystem::path& path, const AnimationClipData& clip, std::string* error=nullptr);
[[nodiscard]] bool loadClipJson(const std::filesystem::path& path, AnimationClipData& output, std::string* error=nullptr);

struct RootMotionDelta final { core::Vec3 translation{}; core::Quat rotation{}; };
class RootMotionExtractor final {
public: void reset()noexcept{hasPrevious_=false;previous_={};} [[nodiscard]] RootMotionDelta extract(const BoneTransform& root)noexcept;
private: BoneTransform previous_{}; bool hasPrevious_{};
};

/**
 * Renderer-independent pose animator. It joins clip sampling with the state
 * machine, applies transition cross-fades, dispatches active-clip events and
 * optionally extracts root motion from bone zero.
 */
class PoseAnimator final {
public:
    using EventCallback = std::function<void(const std::string& clip, const AnimationEventMarker& event)>;
    bool setSkeleton(Skeleton skeleton, std::string* error=nullptr);
    bool addClip(AnimationClipData clip, std::string* error=nullptr);
    bool addTransition(AnimationTransition transition);
    bool play(const std::string& clip, bool restart=true);
    bool crossFadeTo(const std::string& clip, float durationSec, bool restart=true);
    bool seek(float timeSec) noexcept;
    bool setPlaybackRate(float rate) noexcept;
    bool setLayers(std::vector<AnimationLayer> layers, std::string* error=nullptr);
    void clearLayers() noexcept { m_layers.clear(); }
    [[nodiscard]] std::size_t layerCount() const noexcept { return m_layers.size(); }
    void setPaused(bool paused) noexcept { m_paused = paused; }
    void stop() noexcept;
    [[nodiscard]] bool paused() const noexcept { return m_paused; }
    [[nodiscard]] float playbackRate() const noexcept { return m_playbackRate; }
    void setBool(std::string name, bool value) { m_stateMachine.setBool(std::move(name), value); }
    void setFloat(std::string name, float value) { m_stateMachine.setFloat(std::move(name), value); }
    void setInt(std::string name, std::int64_t value) { m_stateMachine.setInt(std::move(name), value); }
    void setTrigger(std::string name) { m_stateMachine.setTrigger(std::move(name)); }
    void resetTrigger(const std::string& name) { m_stateMachine.resetTrigger(name); }
    void setEventCallback(EventCallback callback) { m_eventCallback = std::move(callback); }
    void setRootMotionEnabled(bool enabled) noexcept { m_rootMotionEnabled = enabled; if (!enabled) m_rootMotion.reset(); }
    [[nodiscard]] bool update(float deltaSec, std::string* error=nullptr);
    [[nodiscard]] const Pose& pose() const noexcept { return m_pose; }
    [[nodiscard]] const RootMotionDelta& rootMotionDelta() const noexcept { return m_rootMotionDelta; }
    [[nodiscard]] const std::string& lastEventError() const noexcept { return m_lastEventError; }
    [[nodiscard]] const AnimationStateMachine& stateMachine() const noexcept { return m_stateMachine; }
    [[nodiscard]] AnimationStateMachine& stateMachine() noexcept { return m_stateMachine; }
private:
    void dispatchEvents(const AnimationClipData& clip, float fromSec, float toSec);
    Skeleton m_skeleton;
    std::unordered_map<std::string, AnimationClipData> m_clips;
    std::vector<AnimationLayer> m_layers;
    AnimationStateMachine m_stateMachine;
    Pose m_pose;
    RootMotionExtractor m_rootMotion;
    RootMotionDelta m_rootMotionDelta{};
    EventCallback m_eventCallback;
    std::string m_lastEventError;
    bool m_rootMotionEnabled{false};
    bool m_paused{false};
    float m_playbackRate{1.0f};
    bool m_eventStartPending{true};
};
[[nodiscard]] bool solveFabrik(std::span<core::Vec3> joints,core::Vec3 target,unsigned maxIterations=12,float tolerance=0.001f);
[[nodiscard]] bool solveFootPlacement(std::span<core::Vec3> legJoints,core::Vec3 groundTarget,unsigned maxIterations=16,float tolerance=0.002f);

} // namespace irrcry::runtime::animation
