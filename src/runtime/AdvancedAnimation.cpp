#include "runtime/AdvancedAnimation.h"
#include "core/Json.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <system_error>
#include <unordered_set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace irrcry::runtime::animation {
namespace {
constexpr float kEpsilon=1.0e-7f;
float length(core::Vec3 v)noexcept{return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);}
core::Vec3 normalize(core::Vec3 v)noexcept{const float n=length(v);return n>kEpsilon?v*(1.0f/n):core::Vec3{};}
core::Quat normalize(core::Quat q)noexcept{const float n=std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);if(n<kEpsilon)return {};return {q.x/n,q.y/n,q.z/n,q.w/n};}
core::Quat conjugate(core::Quat q)noexcept{return {-q.x,-q.y,-q.z,q.w};}
core::Quat multiply(core::Quat a,core::Quat b)noexcept{return normalize({a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z});}
core::Quat slerp(core::Quat a,core::Quat b,float t)noexcept{a=normalize(a);b=normalize(b);float d=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;if(d<0){b={-b.x,-b.y,-b.z,-b.w};d=-d;}if(d>0.9995f)return normalize({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t});const float theta=std::acos(std::clamp(d,-1.0f,1.0f)),sn=std::sin(theta);if(std::abs(sn)<kEpsilon)return a;const float wa=std::sin((1-t)*theta)/sn,wb=std::sin(t*theta)/sn;return normalize({a.x*wa+b.x*wb,a.y*wa+b.y*wb,a.z*wa+b.z*wb,a.w*wa+b.w*wb});}
core::Vec3 lerp(core::Vec3 a,core::Vec3 b,float t)noexcept{return a*(1.0f-t)+b*t;}
core::Vec3 hermite(core::Vec3 p0,core::Vec3 p1,core::Vec3 m0,core::Vec3 m1,float t,float span)noexcept{const float t2=t*t,t3=t2*t;return p0*(2*t3-3*t2+1)+m0*((t3-2*t2+t)*span)+p1*(-2*t3+3*t2)+m1*((t3-t2)*span);}
float keyTime(float t,float duration,bool looping){if(!std::isfinite(t))return 0.0f;if(!looping)return std::clamp(t,0.0f,duration);float v=std::fmod(t,duration);if(v<0)v+=duration;return v;}
core::Vec3 sampleVector(const std::vector<VectorKeyframe>& keys,float t,core::Vec3 fallback){if(keys.empty())return fallback;if(t<=keys.front().timeSec)return keys.front().value;if(t>=keys.back().timeSec)return keys.back().value;auto it=std::upper_bound(keys.begin(),keys.end(),t,[](float v,const VectorKeyframe&k){return v<k.timeSec;});const auto&b=*it;const auto&a=*(it-1);const float span=std::max(kEpsilon,b.timeSec-a.timeSec);float u=std::clamp((t-a.timeSec)/span,0.0f,1.0f);switch(a.interpolation){case KeyInterpolation::Step:return a.value;case KeyInterpolation::Linear:return lerp(a.value,b.value,u);case KeyInterpolation::Smooth:u=u*u*(3.0f-2.0f*u);return lerp(a.value,b.value,u);case KeyInterpolation::CubicHermite:return hermite(a.value,b.value,a.tangentOut,b.tangentIn,u,span);}return a.value;}
core::Quat sampleRotation(const std::vector<RotationKeyframe>&keys,float t,core::Quat fallback){if(keys.empty())return fallback;if(t<=keys.front().timeSec)return normalize(keys.front().value);if(t>=keys.back().timeSec)return normalize(keys.back().value);auto it=std::upper_bound(keys.begin(),keys.end(),t,[](float v,const RotationKeyframe&k){return v<k.timeSec;});const auto&b=*it;const auto&a=*(it-1);const float span=std::max(kEpsilon,b.timeSec-a.timeSec);float u=std::clamp((t-a.timeSec)/span,0.0f,1.0f);if(a.interpolation==KeyInterpolation::Step)return normalize(a.value);if(a.interpolation==KeyInterpolation::Smooth)u=u*u*(3.0f-2.0f*u);return slerp(a.value,b.value,u);}
bool finite(core::Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}bool finite(core::Quat q){return std::isfinite(q.x)&&std::isfinite(q.y)&&std::isfinite(q.z)&&std::isfinite(q.w);}
bool sortedVectorKeys(const std::vector<VectorKeyframe>&keys,float duration){float previous=-1.0f;for(const auto&k:keys){if(!std::isfinite(k.timeSec)||k.timeSec<0||k.timeSec>duration||k.timeSec<previous||!finite(k.value)||!finite(k.tangentIn)||!finite(k.tangentOut))return false;previous=k.timeSec;}return true;}
bool sortedRotationKeys(const std::vector<RotationKeyframe>&keys,float duration){float previous=-1.0f;for(const auto&k:keys){if(!std::isfinite(k.timeSec)||k.timeSec<0||k.timeSec>duration||k.timeSec<previous||!finite(k.value))return false;previous=k.timeSec;}return true;}
using JsonValue = core::json::Value;
JsonValue vec3Json(core::Vec3 v){return JsonValue::Array{JsonValue(v.x),JsonValue(v.y),JsonValue(v.z)};}
JsonValue quatJson(core::Quat q){return JsonValue::Array{JsonValue(q.x),JsonValue(q.y),JsonValue(q.z),JsonValue(q.w)};}
bool readNumber(const JsonValue* v,float& out){if(!v||!v->isNumber()||!std::isfinite(v->number()))return false;out=static_cast<float>(v->number());return true;}
bool readVec3(const JsonValue* v,core::Vec3& out){if(!v||!v->isArray()||v->array().size()!=3)return false;return readNumber(&v->array()[0],out.x)&&readNumber(&v->array()[1],out.y)&&readNumber(&v->array()[2],out.z);}
bool readQuat(const JsonValue* v,core::Quat& out){if(!v||!v->isArray()||v->array().size()!=4)return false;return readNumber(&v->array()[0],out.x)&&readNumber(&v->array()[1],out.y)&&readNumber(&v->array()[2],out.z)&&readNumber(&v->array()[3],out.w);}
bool validateClip(const AnimationClipData& clip,std::string* error){if(clip.name.empty()||clip.name.size()>256||!std::isfinite(clip.durationSec)||clip.durationSec<=0||clip.durationSec>86400||clip.tracks.size()>4096||clip.events.size()>100000){if(error)*error="Animation clip metadata exceeds valid bounds";return false;}std::unordered_set<std::uint32_t> seen;for(const auto& t:clip.tracks){if(!seen.insert(t.boneIndex).second||!sortedVectorKeys(t.translations,clip.durationSec)||!sortedVectorKeys(t.scales,clip.durationSec)||!sortedRotationKeys(t.rotations,clip.durationSec)){if(error)*error="Animation clip contains duplicate tracks or invalid keyframes";return false;}}float previous=-1.0f;for(const auto& e:clip.events){if(e.name.empty()||e.name.size()>256||e.payload.size()>4096||!std::isfinite(e.timeSec)||e.timeSec<0||e.timeSec>clip.durationSec||e.timeSec<previous){if(error)*error="Animation clip contains invalid or unsorted event markers";return false;}previous=e.timeSec;}return true;}
}

bool Skeleton::validate(std::string* error)const{std::unordered_set<std::string> names;names.reserve(bones.size());for(std::size_t i=0;i<bones.size();++i){const auto&b=bones[i];if(b.name.empty()||!names.insert(b.name).second){if(error)*error="Skeleton contains an empty or duplicate bone name";return false;}if(b.parent>=static_cast<std::int32_t>(bones.size())||b.parent==static_cast<std::int32_t>(i)||b.parent< -1){if(error)*error="Skeleton has an invalid parent index";return false;}if(b.parent>=static_cast<std::int32_t>(i)){if(error)*error="Skeleton bones must be parent-before-child to guarantee acyclic hierarchy";return false;}if(!finite(b.bindTranslation)||!finite(b.bindRotation)||!finite(b.bindScale)){if(error)*error="Skeleton contains a non-finite bind transform";return false;}}return true;}
std::int32_t Skeleton::findBone(std::string_view name)const noexcept{for(std::size_t i=0;i<bones.size();++i)if(bones[i].name==name)return static_cast<std::int32_t>(i);return -1;}

std::string serializeClipJson(const AnimationClipData& clip){
    using core::json::Value; Value root(Value::Object{}); root["schemaVersion"]=1; root["name"]=clip.name; root["durationSec"]=clip.durationSec; root["looping"]=clip.looping;
    Value::Array tracks; for(const auto& t:clip.tracks){Value item(Value::Object{});item["boneIndex"]=static_cast<double>(t.boneIndex);auto encodeVector=[&](const std::vector<VectorKeyframe>& keys){Value::Array out;for(const auto& k:keys){Value key(Value::Object{});key["timeSec"]=k.timeSec;key["value"]=vec3Json(k.value);key["tangentIn"]=vec3Json(k.tangentIn);key["tangentOut"]=vec3Json(k.tangentOut);key["interpolation"]=static_cast<int>(k.interpolation);out.push_back(std::move(key));}return Value(std::move(out));};auto encodeRotation=[&](const std::vector<RotationKeyframe>& keys){Value::Array out;for(const auto& k:keys){Value key(Value::Object{});key["timeSec"]=k.timeSec;key["value"]=quatJson(k.value);key["interpolation"]=static_cast<int>(k.interpolation);out.push_back(std::move(key));}return Value(std::move(out));};item["translations"]=encodeVector(t.translations);item["rotations"]=encodeRotation(t.rotations);item["scales"]=encodeVector(t.scales);tracks.push_back(std::move(item));}root["tracks"]=std::move(tracks);
    Value::Array events;for(const auto& e:clip.events){Value item(Value::Object{});item["timeSec"]=e.timeSec;item["name"]=e.name;item["payload"]=e.payload;events.push_back(std::move(item));}root["events"]=std::move(events);return core::json::dump(root,2);
}
bool parseClipJson(std::string_view source,AnimationClipData& output,std::string* error){
    try{using namespace core::json;const auto root=Parser(source).parse();if(!root.isObject())throw std::runtime_error("animation clip root must be an object");std::uint32_t version{};if(!asUInt(root.get("schemaVersion"),version)||version!=1)throw std::runtime_error("unsupported animation clip schemaVersion");AnimationClipData clip;if(!asString(root.get("name"),clip.name)||!readNumber(root.get("durationSec"),clip.durationSec))throw std::runtime_error("animation clip requires name and durationSec");const auto* looping=root.get("looping");if(!looping||!looping->isBool())throw std::runtime_error("animation clip looping must be boolean");clip.looping=looping->boolean();const auto* tracks=root.get("tracks");if(!tracks||!tracks->isArray()||tracks->array().size()>4096)throw std::runtime_error("animation tracks array is missing or too large");
        auto parseVectorKeys=[&](const Value* array,std::vector<VectorKeyframe>& keys){if(!array||!array->isArray()||array->array().size()>1000000)throw std::runtime_error("invalid vector key array");for(const auto& item:array->array()){VectorKeyframe k;float interpolation{};if(!item.isObject()||!readNumber(item.get("timeSec"),k.timeSec)||!readVec3(item.get("value"),k.value)||!readVec3(item.get("tangentIn"),k.tangentIn)||!readVec3(item.get("tangentOut"),k.tangentOut)||!readNumber(item.get("interpolation"),interpolation)||interpolation<0||interpolation>3||std::floor(interpolation)!=interpolation)throw std::runtime_error("invalid vector keyframe");k.interpolation=static_cast<KeyInterpolation>(static_cast<unsigned>(interpolation));keys.push_back(k);}};
        auto parseRotationKeys=[&](const Value* array,std::vector<RotationKeyframe>& keys){if(!array||!array->isArray()||array->array().size()>1000000)throw std::runtime_error("invalid rotation key array");for(const auto& item:array->array()){RotationKeyframe k;float interpolation{};if(!item.isObject()||!readNumber(item.get("timeSec"),k.timeSec)||!readQuat(item.get("value"),k.value)||!readNumber(item.get("interpolation"),interpolation)||interpolation<0||interpolation>2||std::floor(interpolation)!=interpolation)throw std::runtime_error("invalid rotation keyframe");k.interpolation=static_cast<KeyInterpolation>(static_cast<unsigned>(interpolation));keys.push_back(k);}};
        for(const auto& item:tracks->array()){if(!item.isObject())throw std::runtime_error("animation track must be an object");std::uint32_t bone{};if(!asUInt(item.get("boneIndex"),bone))throw std::runtime_error("animation track requires a valid boneIndex");BoneAnimationTrack t;t.boneIndex=bone;parseVectorKeys(item.get("translations"),t.translations);parseRotationKeys(item.get("rotations"),t.rotations);parseVectorKeys(item.get("scales"),t.scales);clip.tracks.push_back(std::move(t));}
        if(const auto* events=root.get("events")){if(!events->isArray()||events->array().size()>100000)throw std::runtime_error("invalid animation events array");for(const auto& item:events->array()){AnimationEventMarker e;if(!item.isObject()||!readNumber(item.get("timeSec"),e.timeSec)||!asString(item.get("name"),e.name))throw std::runtime_error("invalid animation event marker");asString(item.get("payload"),e.payload);clip.events.push_back(std::move(e));}}
        std::string validation;if(!validateClip(clip,&validation))throw std::runtime_error(validation);output=std::move(clip);return true;
    }catch(const std::exception& e){if(error)*error=e.what();return false;}
}
bool saveClipJson(const std::filesystem::path& path, const AnimationClipData& clip, std::string* error) {
    try {
        std::string validation;
        if (!validateClip(clip, &validation)) throw std::runtime_error(validation);
        if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
        auto temporary = path; temporary += ".tmp";
        const auto source = serializeClipJson(clip);
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            if (!file) throw std::runtime_error("cannot create animation clip file");
            file.write(source.data(), static_cast<std::streamsize>(source.size()));
            file.flush();
            if (!file) throw std::runtime_error("failed to write animation clip file");
        }
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const auto code = static_cast<unsigned long>(GetLastError());
            std::filesystem::remove(temporary);
            throw std::runtime_error("cannot commit animation clip; Win32 error " + std::to_string(code));
        }
#else
        std::error_code ec;
        std::filesystem::rename(temporary, path, ec);
        if (ec) { std::filesystem::remove(temporary); throw std::runtime_error("cannot atomically replace animation clip: " + ec.message()); }
#endif
        return true;
    } catch (const std::exception& exception) { if (error) *error = exception.what(); return false; }
}
bool loadClipJson(const std::filesystem::path& path, AnimationClipData& output, std::string* error) {
    try {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (!ec && size > 64u * 1024u * 1024u) throw std::runtime_error("animation clip file exceeds 64 MiB limit");
        std::ifstream file(path, std::ios::binary);
        if (!file) throw std::runtime_error("cannot open animation clip file");
        std::string source((std::istreambuf_iterator<char>(file)), {});
        if (source.size() > 64u * 1024u * 1024u) throw std::runtime_error("animation clip file exceeds 64 MiB limit");
        return parseClipJson(source, output, error);
    } catch (const std::exception& exception) { if (error) *error = exception.what(); return false; }
}

bool retargetPose(const Skeleton&src,const Pose&srcPose,const Skeleton&dst,Pose&dstPose,const RetargetProfile&profile,std::string*error){if(!src.validate(error)||!dst.validate(error))return false;if(srcPose.local.size()!=src.bones.size()){if(error)*error="Source pose bone count does not match source skeleton";return false;}Pose output;output.local.reserve(dst.bones.size());for(const auto&b:dst.bones)output.local.push_back({b.bindTranslation,normalize(b.bindRotation),b.bindScale});std::unordered_set<std::int32_t>mapped;for(const auto&r:profile.rules){const auto si=src.findBone(r.sourceBone),di=dst.findBone(r.targetBone);if(si<0||di<0){if(error)*error="Retarget profile references a missing source or target bone";return false;}if(!mapped.insert(di).second){if(error)*error="Retarget profile maps multiple source bones to one target bone";return false;}if(!std::isfinite(r.translationScale)||!std::isfinite(r.weight)||r.weight<0||r.weight>1){if(error)*error="Retarget rule has an invalid scale or weight";return false;}const auto&s=srcPose.local[static_cast<std::size_t>(si)];auto&t=output.local[static_cast<std::size_t>(di)];const float w=r.weight;if(r.copyTranslation)t.translation=lerp(t.translation,dst.bones[static_cast<std::size_t>(di)].bindTranslation+(s.translation-src.bones[static_cast<std::size_t>(si)].bindTranslation)*r.translationScale,w);if(r.copyRotation)t.rotation=slerp(t.rotation,s.rotation,w);if(r.copyScale)t.scale=lerp(t.scale,s.scale,w);}dstPose=std::move(output);return true;}
bool blendPoses(const Pose& a, const Pose& b, float weight, Pose& out) {
    if (a.local.size() != b.local.size() || !std::isfinite(weight)) return false;
    const float t = std::clamp(weight, 0.0f, 1.0f);
    Pose result; result.local.resize(a.local.size());
    for (std::size_t i = 0; i < a.local.size(); ++i) {
        if (!finite(a.local[i].translation) || !finite(a.local[i].rotation) || !finite(a.local[i].scale) ||
            !finite(b.local[i].translation) || !finite(b.local[i].rotation) || !finite(b.local[i].scale)) return false;
        result.local[i].translation = lerp(a.local[i].translation, b.local[i].translation, t);
        result.local[i].scale = lerp(a.local[i].scale, b.local[i].scale, t);
        result.local[i].rotation = slerp(a.local[i].rotation, b.local[i].rotation, t);
    }
    out = std::move(result); return true;
}

bool sampleClip(const Skeleton&skeleton,const AnimationClipData&clip,float time,Pose&out,std::string*error){if(!skeleton.validate(error))return false;if(!std::isfinite(time)){if(error)*error="Animation sample time must be finite";return false;}if(!validateClip(clip,error))return false;Pose pose;pose.local.reserve(skeleton.bones.size());for(const auto&b:skeleton.bones)pose.local.push_back({b.bindTranslation,normalize(b.bindRotation),b.bindScale});std::unordered_set<std::uint32_t>seen;for(const auto&t:clip.tracks){if(t.boneIndex>=skeleton.bones.size()||!seen.insert(t.boneIndex).second){if(error)*error="Animation clip has an invalid or duplicate bone track";return false;}if(!sortedVectorKeys(t.translations,clip.durationSec)||!sortedVectorKeys(t.scales,clip.durationSec)||!sortedRotationKeys(t.rotations,clip.durationSec)){if(error)*error="Animation clip contains invalid, unsorted or out-of-range keys";return false;}const auto&bind=skeleton.bones[t.boneIndex];auto&dst=pose.local[t.boneIndex];const float sampleTime=keyTime(time,clip.durationSec,clip.looping);dst.translation=sampleVector(t.translations,sampleTime,bind.bindTranslation);dst.rotation=sampleRotation(t.rotations,sampleTime,bind.bindRotation);dst.scale=sampleVector(t.scales,sampleTime,bind.bindScale);}out=std::move(pose);return true;}

bool blendAnimationLayers(const Pose& base, std::span<const AnimationLayer> layers, Pose& out, std::string* error) {
    Pose result = base;
    for (const auto& layer : layers) {
        if (layer.pose.local.size() != base.local.size() || !std::isfinite(layer.weight) ||
            (!layer.boneMask.empty() && layer.boneMask.size() != base.local.size()) ||
            (!layer.referencePose.local.empty() && layer.referencePose.local.size() != base.local.size())) {
            if (error) *error = "Animation layer has incompatible pose, reference pose or mask dimensions";
            return false;
        }
        for (std::size_t i = 0; i < result.local.size(); ++i) {
            float weight = std::clamp(layer.weight, 0.0f, 1.0f);
            if (!layer.boneMask.empty()) {
                if (!std::isfinite(layer.boneMask[i])) { if (error) *error = "Animation bone mask contains a non-finite weight"; return false; }
                weight *= std::clamp(layer.boneMask[i], 0.0f, 1.0f);
            }
            if (weight <= 0.0f) continue;
            const auto& source = layer.pose.local[i];
            const BoneTransform reference = layer.referencePose.local.empty() ? BoneTransform{} : layer.referencePose.local[i];
            auto& destination = result.local[i];
            if (!finite(source.translation) || !finite(source.rotation) || !finite(source.scale) ||
                !finite(reference.translation) || !finite(reference.rotation) || !finite(reference.scale)) {
                if (error) *error = "Animation layer contains non-finite transforms";
                return false;
            }
            if (layer.additive) {
                const auto translationDelta = source.translation - reference.translation;
                const auto rotationDelta = multiply(conjugate(normalize(reference.rotation)), normalize(source.rotation));
                const auto weightedRotation = slerp(core::Quat{}, rotationDelta, weight);
                auto scaleRatio = [](float value, float referenceValue) { return std::abs(referenceValue) > kEpsilon ? value / referenceValue : 1.0f; };
                const core::Vec3 ratio{scaleRatio(source.scale.x, reference.scale.x), scaleRatio(source.scale.y, reference.scale.y), scaleRatio(source.scale.z, reference.scale.z)};
                destination.translation = destination.translation + translationDelta * weight;
                destination.rotation = multiply(destination.rotation, weightedRotation);
                destination.scale = {destination.scale.x * (1.0f + (ratio.x - 1.0f) * weight), destination.scale.y * (1.0f + (ratio.y - 1.0f) * weight), destination.scale.z * (1.0f + (ratio.z - 1.0f) * weight)};
            } else {
                destination.translation = lerp(destination.translation, source.translation, weight);
                destination.rotation = slerp(destination.rotation, source.rotation, weight);
                destination.scale = lerp(destination.scale, source.scale, weight);
            }
        }
    }
    out = std::move(result); return true;
}
bool blendPoses1D(std::span<const Blend1DInput>inputs,float value,Pose&out,std::string*error){if(inputs.empty()||!std::isfinite(value)){if(error)*error="1D blend requires at least one input and a finite parameter";return false;}std::vector<Blend1DInput>sorted(inputs.begin(),inputs.end());std::stable_sort(sorted.begin(),sorted.end(),[](auto&a,auto&b){return a.threshold<b.threshold;});for(const auto&i:sorted)if(!i.pose){if(error)*error="1D blend contains a null pose";return false;}if(sorted.size()==1){out=*sorted.front().pose;return true;}auto hi=std::lower_bound(sorted.begin(),sorted.end(),value,[](const auto&i,float v){return i.threshold<v;});if(hi==sorted.begin()){out=*hi->pose;return true;}if(hi==sorted.end()){out=*sorted.back().pose;return true;}auto lo=hi-1;if(hi->threshold<=lo->threshold){if(error)*error="1D blend thresholds must be strictly increasing";return false;}const float w=(value-lo->threshold)/(hi->threshold-lo->threshold);return blendPoses(*lo->pose,*hi->pose,w,out);}

RootMotionDelta RootMotionExtractor::extract(const BoneTransform&root)noexcept{RootMotionDelta d;if(!hasPrevious_){previous_=root;hasPrevious_=true;return d;}d.translation=root.translation-previous_.translation;d.rotation=multiply(root.rotation,conjugate(previous_.rotation));previous_=root;return d;}

bool PoseAnimator::setSkeleton(Skeleton skeleton,std::string* error){
    if(!skeleton.validate(error))return false;
    for(const auto&[name,clip]:m_clips){(void)name;Pose scratch;if(!sampleClip(skeleton,clip,0.0f,scratch,error))return false;}
    if(!m_layers.empty()){
        Pose bindPose;bindPose.local.reserve(skeleton.bones.size());
        for(const auto& bone:skeleton.bones)bindPose.local.push_back({bone.bindTranslation,normalize(bone.bindRotation),bone.bindScale});
        Pose validation;if(!blendAnimationLayers(bindPose,m_layers,validation,error))return false;
    }
    m_skeleton=std::move(skeleton);m_pose.local.clear();m_pose.local.reserve(m_skeleton.bones.size());for(const auto& b:m_skeleton.bones)m_pose.local.push_back({b.bindTranslation,normalize(b.bindRotation),b.bindScale});m_rootMotion.reset();m_eventStartPending=true;return true;
}
bool PoseAnimator::addClip(AnimationClipData clip,std::string* error){if(m_skeleton.bones.empty()){if(error)*error="Set a valid skeleton before adding animation clips";return false;}if(!validateClip(clip,error))return false;Pose validation;if(!sampleClip(m_skeleton,clip,0.0f,validation,error))return false;AnimationClip metadata{clip.name,clip.durationSec,clip.looping};if(!m_stateMachine.addClip(metadata)){if(error)*error="Animation state machine rejected clip metadata";return false;}m_clips.insert_or_assign(clip.name,std::move(clip));return true;}
bool PoseAnimator::addTransition(AnimationTransition transition){if(m_clips.find(transition.from)==m_clips.end()||m_clips.find(transition.to)==m_clips.end())return false;return m_stateMachine.addTransition(std::move(transition));}
bool PoseAnimator::play(const std::string& clip,bool restart){
    const bool changed = m_stateMachine.currentState() != clip;
    if (!m_clips.contains(clip) || !m_stateMachine.play(clip,restart)) return false;
    m_paused = false;
    if (changed || restart) m_eventStartPending = true;
    m_rootMotion.reset(); m_rootMotionDelta = {};
    return true;
}
bool PoseAnimator::crossFadeTo(const std::string& clip,float duration,bool restart){
    const bool changed = m_stateMachine.currentState() != clip;
    if (!m_clips.contains(clip) || !m_stateMachine.crossFadeTo(clip,duration,restart)) return false;
    m_paused = false;
    if (changed || restart) m_eventStartPending = true;
    m_rootMotion.reset(); m_rootMotionDelta = {};
    return true;
}
bool PoseAnimator::seek(float timeSec) noexcept {
    if (!m_stateMachine.seekCurrent(timeSec)) return false;
    m_rootMotion.reset();
    m_rootMotionDelta = {};
    m_eventStartPending = false; // Seeking must not replay markers crossed by the jump.
    return true;
}
bool PoseAnimator::setPlaybackRate(float rate) noexcept {
    if (!std::isfinite(rate) || rate < 0.0f || rate > 8.0f) return false;
    m_playbackRate = rate;
    return true;
}
bool PoseAnimator::setLayers(std::vector<AnimationLayer> layers, std::string* error) {
    if (m_skeleton.bones.empty()) {
        if (error) *error = "Set a valid skeleton before configuring animation layers";
        return false;
    }
    Pose bindPose;
    bindPose.local.reserve(m_skeleton.bones.size());
    for (const auto& bone : m_skeleton.bones)
        bindPose.local.push_back({bone.bindTranslation, normalize(bone.bindRotation), bone.bindScale});
    Pose validation;
    if (!blendAnimationLayers(bindPose, layers, validation, error)) return false;
    m_layers = std::move(layers);
    return true;
}
void PoseAnimator::stop() noexcept {
    m_paused = true;
    m_stateMachine.seekCurrent(0.0f);
    m_rootMotion.reset();
    m_rootMotionDelta = {};
    m_eventStartPending = true;
}
void PoseAnimator::dispatchEvents(const AnimationClipData& clip, float fromSec, float toUnwrappedSec) {
    if (!m_eventCallback || clip.events.empty() || toUnwrappedSec <= fromSec) return;
    auto fire = [&](const AnimationEventMarker& event) {
        try { m_eventCallback(clip.name, event); }
        catch (const std::exception& exception) { m_lastEventError = exception.what(); }
        catch (...) { m_lastEventError = "Unknown exception in animation event callback"; }
    };
    if (!clip.looping) {
        const float end = std::min(toUnwrappedSec, clip.durationSec);
        for (const auto& event : clip.events) if (event.timeSec > fromSec + 1.0e-7f && event.timeSec <= end + 1.0e-6f) fire(event);
        return;
    }
    const auto firstCycle = static_cast<std::int64_t>(std::max(0.0f, std::floor(std::max(0.0f, fromSec) / clip.durationSec)));
    const auto lastCycle = static_cast<std::int64_t>(std::max(0.0f, std::floor(std::max(0.0f, toUnwrappedSec) / clip.durationSec)));
    for (auto cycle = firstCycle; cycle <= lastCycle; ++cycle) {
        const float cycleOffset = static_cast<float>(cycle) * clip.durationSec;
        for (const auto& event : clip.events) {
            const float eventTime = cycleOffset + event.timeSec;
            if (eventTime > fromSec + 1.0e-7f && eventTime <= toUnwrappedSec + 1.0e-6f) fire(event);
        }
    }
}
bool PoseAnimator::update(float deltaSec, std::string* error) {
    if (m_skeleton.bones.empty()) { if (error) *error = "PoseAnimator has no skeleton"; return false; }
    if (!std::isfinite(deltaSec) || deltaSec < 0.0f) { if (error) *error = "PoseAnimator delta time must be finite and non-negative"; return false; }
    const auto previousName = m_stateMachine.currentState();
    const float previousTime = m_stateMachine.timeInState();
    const float safeDelta = m_paused ? 0.0f : std::min(deltaSec, 0.25f) * m_playbackRate;
    m_stateMachine.update(safeDelta);
    const auto currentName = m_stateMachine.currentState();
    const auto current = m_clips.find(currentName);
    if (current == m_clips.end()) { if (error) *error = "Current animation state has no registered clip"; return false; }
    Pose currentPose;
    if (!sampleClip(m_skeleton, current->second, m_stateMachine.timeInState(), currentPose, error)) return false;
    Pose finalPose = std::move(currentPose);
    if (!m_stateMachine.previousState().empty()) {
        const auto previous = m_clips.find(m_stateMachine.previousState());
        if (previous != m_clips.end()) {
            Pose previousPose;
            const float previousSampleTime = m_stateMachine.previousNormalizedTime() * previous->second.durationSec;
            if (!sampleClip(m_skeleton, previous->second, previousSampleTime, previousPose, error)) return false;
            if (!blendPoses(previousPose, finalPose, m_stateMachine.transitionWeight(), finalPose)) {
                if (error) *error = "Could not blend animation transition poses";
                return false;
            }
        }
    }
    if (!m_layers.empty()) {
        Pose layeredPose;
        if (!blendAnimationLayers(finalPose, m_layers, layeredPose, error)) return false;
        finalPose = std::move(layeredPose);
    }
    m_pose = std::move(finalPose);
    m_lastEventError.clear();
    const bool clipStarted = m_eventStartPending || previousName != currentName;
    const float eventFrom = clipStarted ? -1.0e-6f : previousTime;
    const float eventTo = clipStarted ? safeDelta : previousTime + safeDelta;
    if (safeDelta > 0.0f) {
        dispatchEvents(current->second, eventFrom, eventTo);
        m_eventStartPending = false;
    }
    if (m_rootMotionEnabled && !m_pose.local.empty()) {
        if (previousName != currentName) m_rootMotion.reset();
        m_rootMotionDelta = m_rootMotion.extract(m_pose.local.front());
    } else { m_rootMotionDelta = {}; m_rootMotion.reset(); }
    return true;
}
bool solveFabrik(std::span<core::Vec3>joints,core::Vec3 target,unsigned iterations,float tolerance){if(joints.size()<2||!finite(target)||iterations==0||!std::isfinite(tolerance)||tolerance<=0)return false;for(const auto&j:joints)if(!finite(j))return false;const std::size_t n=joints.size();std::vector<float>lengths(n-1);float total=0;for(std::size_t i=0;i+1<n;++i){lengths[i]=length(joints[i+1]-joints[i]);if(!std::isfinite(lengths[i])||lengths[i]<1e-6f)return false;total+=lengths[i];}const auto root=joints.front();const float dist=length(target-root);if(dist>=total){const auto dir=normalize(target-root);for(std::size_t i=1;i<n;++i)joints[i]=joints[i-1]+dir*lengths[i-1];return false;}const float tolSq=tolerance*tolerance;for(unsigned it=0;it<iterations;++it){joints.back()=target;for(std::size_t i=n-1;i>0;--i){const auto dir=normalize(joints[i-1]-joints[i]);joints[i-1]=joints[i]+dir*lengths[i-1];}joints.front()=root;for(std::size_t i=0;i+1<n;++i){const auto dir=normalize(joints[i+1]-joints[i]);joints[i+1]=joints[i]+dir*lengths[i];}const auto d=joints.back()-target;if(d.x*d.x+d.y*d.y+d.z*d.z<=tolSq)return true;}const auto d=joints.back()-target;return d.x*d.x+d.y*d.y+d.z*d.z<=tolSq*16;}
bool solveFootPlacement(std::span<core::Vec3>leg,core::Vec3 target,unsigned iterations,float tolerance){return solveFabrik(leg,target,iterations,tolerance);}

} // namespace irrcry::runtime::animation
