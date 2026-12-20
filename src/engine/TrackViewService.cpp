#include "engine/TrackViewService.h"
#include "core/Json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace irrcry::engine {
namespace {
float finiteOr(float v,float fallback=0.0f) noexcept { return std::isfinite(v)?v:fallback; }
float clampTime(float t,float duration) noexcept { return std::clamp(finiteOr(t),0.0f,std::max(0.0f,duration)); }
float hermite(float p0,float p1,float m0,float m1,float t) noexcept {
    const float t2=t*t,t3=t2*t;
    return (2*t3-3*t2+1)*p0+(t3-2*t2+t)*m0+(-2*t3+3*t2)*p1+(t3-t2)*m1;
}
}

bool trackPropertyFromString(const std::string& s,TrackProperty& out) noexcept {
    for(auto p:{TrackProperty::PositionX,TrackProperty::PositionY,TrackProperty::PositionZ,TrackProperty::RotX,TrackProperty::RotY,TrackProperty::RotZ,TrackProperty::ScaleX,TrackProperty::ScaleY,TrackProperty::ScaleZ,TrackProperty::Visible})
        if(toString(p)==s){out=p;return true;}
    return false;
}
std::string toString(TrackInterpolation m){switch(m){case TrackInterpolation::Step:return "step";case TrackInterpolation::Linear:return "linear";case TrackInterpolation::Smooth:return "smooth";case TrackInterpolation::CubicHermite:return "cubic";}return "smooth";}
bool trackInterpolationFromString(const std::string&s,TrackInterpolation&out)noexcept{if(s=="step")out=TrackInterpolation::Step;else if(s=="linear")out=TrackInterpolation::Linear;else if(s=="smooth")out=TrackInterpolation::Smooth;else if(s=="cubic")out=TrackInterpolation::CubicHermite;else return false;return true;}

void TrackViewService::clear(){m_sequence=TrackSequence{};m_currentTime=0.0f;m_playDirection=1;m_playing=false;}
void TrackViewService::setDuration(float seconds){m_sequence.durationSec=std::clamp(finiteOr(seconds,0.5f),0.5f,86400.0f);m_currentTime=clampTime(m_currentTime,m_sequence.durationSec);for(auto& t:m_sequence.tracks)for(auto& k:t.keys)k.timeSec=clampTime(k.timeSec,m_sequence.durationSec);for(auto& m:m_sequence.markers)m.timeSec=clampTime(m.timeSec,m_sequence.durationSec);}
void TrackViewService::setFrameRate(float fps)noexcept{if(std::isfinite(fps))m_sequence.frameRate=std::clamp(fps,1.0f,240.0f);}
void TrackViewService::setCurrentTime(float timeSec){m_currentTime=clampTime(timeSec,m_sequence.durationSec);}
float TrackViewService::snapTimeToFrame(float timeSec)const noexcept{const float fps=std::clamp(finiteOr(m_sequence.frameRate,30.0f),1.0f,240.0f);return clampTime(std::round(finiteOr(timeSec)*fps)/fps,m_sequence.durationSec);}

void TrackViewService::addKeyframe(core::EntityId entityId,TrackProperty prop,float timeSec,float value,bool smooth,TrackInterpolation interpolation,float tangentIn,float tangentOut){
    if(!entityId.isValid()||!std::isfinite(timeSec)||!std::isfinite(value)||!std::isfinite(tangentIn)||!std::isfinite(tangentOut))return;
    if(!smooth && interpolation==TrackInterpolation::Smooth) interpolation=TrackInterpolation::Linear;
    const float t=clampTime(timeSec,m_sequence.durationSec);EntityTrack* target=nullptr;
    for(auto& track:m_sequence.tracks)if(track.entityId==entityId&&track.property==prop){target=&track;break;}
    if(!target){m_sequence.tracks.push_back({entityId,prop,{}});target=&m_sequence.tracks.back();}
    for(auto& key:target->keys)if(std::abs(key.timeSec-t)<1.0e-5f){key.value=value;key.smooth=smooth;key.interpolation=interpolation;key.tangentIn=tangentIn;key.tangentOut=tangentOut;return;}
    target->keys.push_back({t,value,smooth,interpolation,tangentIn,tangentOut});
    std::stable_sort(target->keys.begin(),target->keys.end(),[](const auto&a,const auto&b){return a.timeSec<b.timeSec;});
}
bool TrackViewService::setKeyframeInterpolation(core::EntityId entityId, TrackProperty prop, std::size_t index,
                                                    TrackInterpolation mode, float tangentIn, float tangentOut) {
    for (auto& track : m_sequence.tracks) {
        if (track.entityId != entityId || track.property != prop) continue;
        if (index >= track.keys.size() || !std::isfinite(tangentIn) || !std::isfinite(tangentOut)) return false;
        auto& key = track.keys[index];
        key.interpolation = mode;
        key.smooth = mode == TrackInterpolation::Smooth;
        key.tangentIn = tangentIn;
        key.tangentOut = tangentOut;
        return true;
    }
    return false;
}
void TrackViewService::removeTrack(std::size_t i){if(i<m_sequence.tracks.size())m_sequence.tracks.erase(m_sequence.tracks.begin()+static_cast<std::ptrdiff_t>(i));}
void TrackViewService::addMarker(SequenceMarker m){if(m.name.empty()||!std::isfinite(m.timeSec))return;m.timeSec=clampTime(m.timeSec,m_sequence.durationSec);m_sequence.markers.push_back(std::move(m));std::stable_sort(m_sequence.markers.begin(),m_sequence.markers.end(),[](const auto&a,const auto&b){return a.timeSec<b.timeSec;});}
bool TrackViewService::removeMarker(std::size_t i){if(i>=m_sequence.markers.size())return false;m_sequence.markers.erase(m_sequence.markers.begin()+static_cast<std::ptrdiff_t>(i));return true;}

float TrackViewService::evaluateTrackValue(const EntityTrack& track, float timeSec) {
    if (track.keys.empty()) return 0.0f;
    if (track.keys.size() == 1 || timeSec <= track.keys.front().timeSec) return track.keys.front().value;
    if (timeSec >= track.keys.back().timeSec) return track.keys.back().value;
    for (std::size_t i = 0; i + 1 < track.keys.size(); ++i) {
        const auto& a = track.keys[i];
        const auto& b = track.keys[i + 1];
        if (timeSec < a.timeSec || timeSec > b.timeSec) continue;
        if (track.property == TrackProperty::Visible || a.interpolation == TrackInterpolation::Step) return a.value;
        const float span = std::max(1.0e-6f, b.timeSec - a.timeSec);
        float t = std::clamp((timeSec - a.timeSec) / span, 0.0f, 1.0f);
        const bool angular = track.property == TrackProperty::RotX ||
            track.property == TrackProperty::RotY || track.property == TrackProperty::RotZ;
        // Euler channels are authored in degrees. Interpolate the shortest arc
        // to avoid a 350 -> 10 degree turn passing through 180 degrees.
        const float delta = angular ? std::remainder(b.value - a.value, 360.0f) : (b.value - a.value);
        const float adjustedEnd = a.value + delta;
        switch (a.interpolation) {
            case TrackInterpolation::Step: return a.value;
            case TrackInterpolation::Linear: break;
            case TrackInterpolation::Smooth: t = t * t * (3.0f - 2.0f * t); break;
            case TrackInterpolation::CubicHermite:
                return hermite(a.value, adjustedEnd, a.tangentOut * span, b.tangentIn * span, t);
        }
        return a.value + delta * t;
    }
    return track.keys.back().value;
}
void TrackViewService::evaluateAt(float timeSec,core::ISceneBridge& scene)const{
    const float t=clampTime(timeSec,m_sequence.durationSec);
    for(const auto& track:m_sequence.tracks){if(!track.entityId.isValid()||track.keys.empty())continue;const float v=evaluateTrackValue(track,t);
        switch(track.property){
            case TrackProperty::PositionX:if(auto p=scene.getEntityPosition(track.entityId)){p->x=v;scene.setEntityPosition(track.entityId,*p);}break;
            case TrackProperty::PositionY:if(auto p=scene.getEntityPosition(track.entityId)){p->y=v;scene.setEntityPosition(track.entityId,*p);}break;
            case TrackProperty::PositionZ:if(auto p=scene.getEntityPosition(track.entityId)){p->z=v;scene.setEntityPosition(track.entityId,*p);}break;
            case TrackProperty::RotX:case TrackProperty::RotY:case TrackProperty::RotZ:if(auto r=scene.getEntityRotation(track.entityId)){if(track.property==TrackProperty::RotX)r->x=v;else if(track.property==TrackProperty::RotY)r->y=v;else r->z=v;scene.setEntityRotation(track.entityId,*r);}break;
            case TrackProperty::ScaleX:case TrackProperty::ScaleY:case TrackProperty::ScaleZ:if(auto s=scene.getEntityScale(track.entityId)){if(track.property==TrackProperty::ScaleX)s->x=v;else if(track.property==TrackProperty::ScaleY)s->y=v;else s->z=v;scene.setEntityScale(track.entityId,*s);}break;
            case TrackProperty::Visible:scene.setEntityVisible(track.entityId,v>=0.5f);break;
        }
    }
}
void TrackViewService::emitMarkers(float from,float to,bool includeFrom)const{if(!m_markerCallback||to<from)return;for(const auto&m:m_sequence.markers){const bool after=includeFrom?m.timeSec>=from:m.timeSec>from;if(after&&m.timeSec<=to){try{m_markerCallback(m);}catch(...){/* Marker callbacks may not unwind through playback. */}}}}
void TrackViewService::tick(float deltaSec,core::ISceneBridge& scene){
    if(!m_playing||!std::isfinite(deltaSec)||deltaSec<=0.0f)return;
    float remaining=std::min(deltaSec,3600.0f);unsigned int guard=0;
    while(remaining>1.0e-7f&&guard++<2048&&m_playing){const float boundary=m_playDirection>0?m_sequence.durationSec:0.0f;const float distance=std::abs(boundary-m_currentTime);const float step=std::min(remaining,distance);const float old=m_currentTime;m_currentTime+=static_cast<float>(m_playDirection)*step; if(m_playDirection>0)emitMarkers(old,m_currentTime,false);else {for(auto it=m_sequence.markers.rbegin();it!=m_sequence.markers.rend();++it)if(it->timeSec<old+1e-6f&&it->timeSec>=m_currentTime-1e-6f&&m_markerCallback){try{m_markerCallback(*it);}catch(...){/* Keep timeline playback alive after callback failures. */}}}remaining-=step;
        if(step>=distance-1e-7f){switch(m_sequence.playbackMode){case SequencePlaybackMode::Once:m_currentTime=boundary;m_playing=false;remaining=0;break;case SequencePlaybackMode::Loop:m_currentTime=m_playDirection>0?0.0f:m_sequence.durationSec;if(m_playDirection>0)emitMarkers(-1.0f,0.0f,true);break;case SequencePlaybackMode::PingPong:m_playDirection=-m_playDirection;break;}}
        if(distance<=1.0e-7f&&m_sequence.playbackMode==SequencePlaybackMode::Loop&&m_sequence.durationSec<=1.0e-7f){m_playing=false;break;}
    }
    evaluateAt(m_currentTime,scene);
}

std::string TrackViewService::toJson()const{
    using namespace core::json;Value root=Value::Object{};root["schemaVersion"]=2;root["name"]=m_sequence.name;root["durationSec"]=m_sequence.durationSec;root["frameRate"]=m_sequence.frameRate;root["looping"]=m_sequence.looping;root["playbackMode"]=m_sequence.playbackMode==SequencePlaybackMode::Once?"once":m_sequence.playbackMode==SequencePlaybackMode::PingPong?"pingpong":"loop";
    Value::Array tracks;for(const auto&t:m_sequence.tracks){Value tv=Value::Object{};tv["entityId"]=std::to_string(t.entityId.value);tv["property"]=toString(t.property);Value::Array keys;for(const auto&k:t.keys){Value kv=Value::Object{};kv["timeSec"]=k.timeSec;kv["value"]=k.value;kv["interpolation"]=toString(k.interpolation);kv["tangentIn"]=k.tangentIn;kv["tangentOut"]=k.tangentOut;keys.push_back(std::move(kv));}tv["keys"]=std::move(keys);tracks.push_back(std::move(tv));}root["tracks"]=std::move(tracks);
    Value::Array markers;for(const auto&m:m_sequence.markers){Value mv=Value::Object{};mv["timeSec"]=m.timeSec;mv["name"]=m.name;mv["payload"]=m.payload;markers.push_back(std::move(mv));}root["markers"]=std::move(markers);return dump(root);
}
bool TrackViewService::fromJson(const std::string& json,TrackSequence& output,std::string* error){
    try{using namespace core::json;const auto root=Parser(json).parse();if(!root.isObject())throw ParseError("track sequence root must be object",0);TrackSequence s;auto readFloat=[](const Value*v,float def){return v&&v->isNumber()?static_cast<float>(v->number()):def;};auto readString=[](const Value*v,std::string&out){if(v&&v->isString())out=v->string();};readString(root.get("name"),s.name);s.durationSec=readFloat(root.get("durationSec"),10.0f);s.frameRate=readFloat(root.get("frameRate"),30.0f);if(auto*v=root.get("looping");v&&v->isBool())s.looping=v->boolean();std::string mode;readString(root.get("playbackMode"),mode);if(mode=="once")s.playbackMode=SequencePlaybackMode::Once;else if(mode=="pingpong")s.playbackMode=SequencePlaybackMode::PingPong;else if(!mode.empty())s.playbackMode=SequencePlaybackMode::Loop;else s.playbackMode=s.looping?SequencePlaybackMode::Loop:SequencePlaybackMode::Once;
        if(!std::isfinite(s.durationSec)||s.durationSec<0.5f||s.durationSec>86400.0f||!std::isfinite(s.frameRate)||s.frameRate<1.0f||s.frameRate>240.0f)throw ParseError("invalid duration or frame rate",0);
        const auto*tracks=root.get("tracks");if(!tracks||!tracks->isArray()||tracks->array().size()>100000)throw ParseError("tracks array missing or too large",0);
        for(const auto&tv:tracks->array()){if(!tv.isObject())throw ParseError("track must be object",0);std::string idText;if(!asString(tv.get("entityId"),idText))throw ParseError("invalid entityId",0);std::uint64_t id{};const auto idResult=std::from_chars(idText.data(),idText.data()+idText.size(),id);if(idResult.ec!=std::errc{}||id==0)throw ParseError("invalid entityId",0);std::string propName;readString(tv.get("property"),propName);TrackProperty prop;if(!trackPropertyFromString(propName,prop))throw ParseError("unknown track property",0);const auto*keys=tv.get("keys");if(!keys||!keys->isArray()||keys->array().size()>100000)throw ParseError("keys array missing or too large",0);EntityTrack track{core::EntityId{id},prop,{}};for(const auto&kv:keys->array()){TrackKeyframe k;k.timeSec=readFloat(kv.get("timeSec"),0);k.value=readFloat(kv.get("value"),0);std::string interp;if(kv.get("interpolation")){readString(kv.get("interpolation"),interp);if(!trackInterpolationFromString(interp,k.interpolation))throw ParseError("unknown key interpolation",0);}else if(auto*v=kv.get("smooth");v&&v->isBool())k.interpolation=v->boolean()?TrackInterpolation::Smooth:TrackInterpolation::Linear;k.smooth=k.interpolation==TrackInterpolation::Smooth;k.tangentIn=readFloat(kv.get("tangentIn"),0);k.tangentOut=readFloat(kv.get("tangentOut"),0);if(!std::isfinite(k.timeSec)||!std::isfinite(k.value)||!std::isfinite(k.tangentIn)||!std::isfinite(k.tangentOut)||k.timeSec<0||k.timeSec>s.durationSec)throw ParseError("invalid keyframe",0);track.keys.push_back(k);}std::stable_sort(track.keys.begin(),track.keys.end(),[](const auto&a,const auto&b){return a.timeSec<b.timeSec;});s.tracks.push_back(std::move(track));}
        if(const auto*markers=root.get("markers");markers){if(!markers->isArray()||markers->array().size()>100000)throw ParseError("invalid markers",0);for(const auto&mv:markers->array()){SequenceMarker m;m.timeSec=readFloat(mv.get("timeSec"),0);readString(mv.get("name"),m.name);readString(mv.get("payload"),m.payload);if(!std::isfinite(m.timeSec)||m.timeSec<0||m.timeSec>s.durationSec||m.name.empty())throw ParseError("invalid sequence marker",0);s.markers.push_back(std::move(m));}}
        std::stable_sort(s.markers.begin(),s.markers.end(),[](const auto&a,const auto&b){return a.timeSec<b.timeSec;});output=std::move(s);return true;
    }catch(const std::exception&ex){if(error)*error=ex.what();return false;}
}
bool TrackViewService::saveToFile(const std::filesystem::path& path, const TrackSequence& sequence, std::string* error) {
    try {
        TrackViewService serializer;
        serializer.m_sequence = sequence;
        const auto text = serializer.toJson();
        if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
        auto temporary = path;
        temporary += ".tmp";
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            if (!file) throw std::runtime_error("cannot open temporary track file");
            file.write(text.data(), static_cast<std::streamsize>(text.size()));
            file.flush();
            if (!file) throw std::runtime_error("failed writing track file");
        }
#ifdef _WIN32
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const auto code = static_cast<unsigned long>(GetLastError());
            std::filesystem::remove(temporary);
            throw std::runtime_error("cannot commit track file; Win32 error " + std::to_string(code));
        }
#else
        std::error_code ec;
        std::filesystem::rename(temporary, path, ec);
        if (ec) { std::filesystem::remove(temporary); throw std::runtime_error("cannot commit track file: " + ec.message()); }
#endif
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}
bool TrackViewService::loadFromFile(const std::filesystem::path&path,TrackSequence&out,std::string*error){std::ifstream f(path,std::ios::binary);if(!f){if(error)*error="cannot open track file";return false;}std::string text((std::istreambuf_iterator<char>(f)),{});if(text.size()>64u*1024u*1024u){if(error)*error="track file exceeds 64 MiB limit";return false;}return fromJson(text,out,error);}

} // namespace irrcry::engine
