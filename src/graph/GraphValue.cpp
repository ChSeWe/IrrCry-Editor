#include "graph/GraphValue.h"

#include <charconv>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace irrcry::graph {
namespace {
constexpr std::size_t kMaxGeometryVertices = 1'000'000;
constexpr std::size_t kMaxGeometryIndices = 6'000'000;

bool parseFloat(const std::string& text, float& value) {
    try { std::size_t used{}; value = std::stof(text, &used); return used == text.size() && std::isfinite(value); }
    catch (...) { return false; }
}
std::vector<std::string> split(const std::string& text, char delimiter) {
    std::vector<std::string> parts;
    std::stringstream stream(text);
    std::string part;
    while (std::getline(stream, part, delimiter)) parts.push_back(std::move(part));
    return parts;
}
}

bool GeometryData::valid() const noexcept {
    if (positions.size() > kMaxGeometryVertices || indices.size() > kMaxGeometryIndices || indices.size() % 3u != 0u)
        return false;
    if (!normals.empty() && normals.size() != positions.size()) return false;
    for (const auto& p : positions)
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
    for (const auto index : indices) if (index >= positions.size()) return false;
    return true;
}

PortValue PortValue::makeDefault(core::PortDataType type) {
    switch (type) {
        case core::PortDataType::Exec: return {type, std::monostate{}};
        case core::PortDataType::Bool: return makeBool(false);
        case core::PortDataType::Int: return makeInt(0);
        case core::PortDataType::Float: return makeFloat(0.0f);
        case core::PortDataType::Vec2: return makeVec2({});
        case core::PortDataType::Vec3: return makeVec3({});
        case core::PortDataType::Vec4: return makeVec4({});
        case core::PortDataType::Quaternion: return makeQuaternion({});
        case core::PortDataType::String: return makeString({});
        case core::PortDataType::EntityReference: return makeEntityId({});
        case core::PortDataType::Geometry: return makeGeometry(std::make_shared<GeometryData>());
    }
    return {};
}

bool PortValue::asBool() const {
    if (const auto* b = std::get_if<bool>(&data)) return *b;
    if (const auto* i = std::get_if<std::int64_t>(&data)) return *i != 0;
    if (const auto* f = std::get_if<float>(&data)) return *f != 0.0f;
    if (const auto* s = std::get_if<std::string>(&data)) return *s == "true" || *s == "1";
    if (const auto* e = std::get_if<core::EntityId>(&data)) return e->isValid();
    return false;
}
std::int64_t PortValue::asInt() const {
    if (const auto* i = std::get_if<std::int64_t>(&data)) return *i;
    if (const auto* b = std::get_if<bool>(&data)) return *b ? 1 : 0;
    if (const auto* f = std::get_if<float>(&data)) return static_cast<std::int64_t>(*f);
    if (const auto* e = std::get_if<core::EntityId>(&data)) return static_cast<std::int64_t>(e->value);
    if (const auto* s = std::get_if<std::string>(&data)) { std::int64_t out{}; std::from_chars(s->data(), s->data()+s->size(), out); return out; }
    return 0;
}
float PortValue::asFloat() const {
    if (const auto* f = std::get_if<float>(&data)) return *f;
    if (const auto* i = std::get_if<std::int64_t>(&data)) return static_cast<float>(*i);
    if (const auto* b = std::get_if<bool>(&data)) return *b ? 1.0f : 0.0f;
    if (const auto* s = std::get_if<std::string>(&data)) { float out{}; return parseFloat(*s, out) ? out : 0.0f; }
    return 0.0f;
}
core::Vec2 PortValue::asVec2() const {
    if (const auto* v = std::get_if<core::Vec2>(&data)) return *v;
    if (const auto* f = std::get_if<float>(&data)) return {*f, *f};
    return {};
}
core::Vec3 PortValue::asVec3() const {
    if (const auto* v = std::get_if<core::Vec3>(&data)) return *v;
    if (const auto* f = std::get_if<float>(&data)) return {*f, *f, *f};
    if (const auto* v2 = std::get_if<core::Vec2>(&data)) return {v2->x, v2->y, 0.0f};
    return {};
}
core::Vec4 PortValue::asVec4() const {
    if (const auto* v = std::get_if<core::Vec4>(&data)) return *v;
    if (const auto* v3 = std::get_if<core::Vec3>(&data)) return {v3->x, v3->y, v3->z, 1.0f};
    return {};
}
core::Quat PortValue::asQuaternion() const {
    if (const auto* q = std::get_if<core::Quat>(&data)) return *q;
    return {};
}
GeometryPtr PortValue::asGeometry() const {
    if (const auto* g = std::get_if<GeometryPtr>(&data)) return *g;
    return std::make_shared<GeometryData>();
}
std::string PortValue::asString() const {
    if (const auto* s = std::get_if<std::string>(&data)) return *s;
    return serializeToString();
}
core::EntityId PortValue::asEntityId() const {
    if (const auto* e = std::get_if<core::EntityId>(&data)) return *e;
    if (const auto* i = std::get_if<std::int64_t>(&data)) return core::EntityId{static_cast<std::uint64_t>(*i > 0 ? *i : 0)};
    return {};
}

std::string PortValue::serializeToString() const {
    std::ostringstream out;
    out << std::setprecision(9);
    switch (type) {
        case core::PortDataType::Exec: return {};
        case core::PortDataType::Bool: return asBool() ? "true" : "false";
        case core::PortDataType::Int: out << asInt(); return out.str();
        case core::PortDataType::Float: out << asFloat(); return out.str();
        case core::PortDataType::Vec2: { const auto v=asVec2(); out<<v.x<<','<<v.y; return out.str(); }
        case core::PortDataType::Vec3: { const auto v=asVec3(); out<<v.x<<','<<v.y<<','<<v.z; return out.str(); }
        case core::PortDataType::Vec4: { const auto v=asVec4(); out<<v.x<<','<<v.y<<','<<v.z<<','<<v.w; return out.str(); }
        case core::PortDataType::Quaternion: { const auto q=asQuaternion(); out<<q.x<<','<<q.y<<','<<q.z<<','<<q.w; return out.str(); }
        case core::PortDataType::String: if (const auto* s=std::get_if<std::string>(&data)) return *s; return {};
        case core::PortDataType::EntityReference: out<<asEntityId().value; return out.str();
        case core::PortDataType::Geometry: {
            const auto g=asGeometry();
            if (!g || !g->valid()) return "G1|0|-|0|-";
            out << "G1|" << g->positions.size() << '|';
            if (g->positions.empty()) out << '-';
            else for (std::size_t i=0;i<g->positions.size();++i) { const auto& p=g->positions[i]; if(i)out<<';'; out<<p.x<<','<<p.y<<','<<p.z; }
            out << '|' << g->indices.size() << '|';
            if (g->indices.empty()) out << '-';
            else for (std::size_t i=0;i<g->indices.size();++i) { if(i)out<<','; out<<g->indices[i]; }
            return out.str();
        }
    }
    return {};
}

PortValue PortValue::deserializeFromString(core::PortDataType type, const std::string& text) {
    switch (type) {
        case core::PortDataType::Exec: return makeDefault(type);
        case core::PortDataType::Bool: return makeBool(text=="true"||text=="1");
        case core::PortDataType::Int: { std::int64_t v{}; std::from_chars(text.data(),text.data()+text.size(),v); return makeInt(v); }
        case core::PortDataType::Float: { float v{}; return makeFloat(parseFloat(text,v)?v:0.0f); }
        case core::PortDataType::Vec2:
        case core::PortDataType::Vec3:
        case core::PortDataType::Vec4:
        case core::PortDataType::Quaternion: {
            const auto parts=split(text,',');
            std::vector<float> v(parts.size());
            for(std::size_t i=0;i<parts.size();++i) if(!parseFloat(parts[i],v[i])) return makeDefault(type);
            if(type==core::PortDataType::Vec2&&v.size()==2)return makeVec2({v[0],v[1]});
            if(type==core::PortDataType::Vec3&&v.size()==3)return makeVec3({v[0],v[1],v[2]});
            if(type==core::PortDataType::Vec4&&v.size()==4)return makeVec4({v[0],v[1],v[2],v[3]});
            if(type==core::PortDataType::Quaternion&&v.size()==4)return makeQuaternion({v[0],v[1],v[2],v[3]});
            return makeDefault(type);
        }
        case core::PortDataType::String: return makeString(text);
        case core::PortDataType::EntityReference: { std::uint64_t v{}; std::from_chars(text.data(),text.data()+text.size(),v); return makeEntityId(core::EntityId{v}); }
        case core::PortDataType::Geometry: {
            auto g=std::make_shared<GeometryData>();
            const auto parts=split(text,'|');
            if(parts.size()!=5||parts[0]!="G1") return makeGeometry(g);
            std::size_t vertexCount{},indexCount{};
            try { vertexCount=std::stoull(parts[1]); indexCount=std::stoull(parts[3]); } catch(...) { return makeGeometry(g); }
            if(vertexCount>kMaxGeometryVertices||indexCount>kMaxGeometryIndices||indexCount%3u!=0u)return makeGeometry(g);
            if(parts[2]!="-") for(const auto& item:split(parts[2],';')) { const auto xyz=split(item,','); float x{},y{},z{}; if(xyz.size()!=3||!parseFloat(xyz[0],x)||!parseFloat(xyz[1],y)||!parseFloat(xyz[2],z))return makeGeometry(std::make_shared<GeometryData>()); g->positions.emplace_back(x,y,z); }
            if(parts[4]!="-") for(const auto& item:split(parts[4],',')) { std::uint32_t idx{}; const auto res=std::from_chars(item.data(),item.data()+item.size(),idx); if(res.ec!=std::errc{})return makeGeometry(std::make_shared<GeometryData>()); g->indices.push_back(idx); }
            if(g->positions.size()!=vertexCount||g->indices.size()!=indexCount||!g->valid())return makeGeometry(std::make_shared<GeometryData>());
            return makeGeometry(std::move(g));
        }
    }
    return makeDefault(type);
}

bool arePortTypesCompatible(core::PortDataType source, core::PortDataType target) noexcept {
    if(source==target)return true;
    if(source==core::PortDataType::Exec||target==core::PortDataType::Exec)return false;
    if(target==core::PortDataType::String)return true;
    if((source==core::PortDataType::Int||source==core::PortDataType::Bool)&&target==core::PortDataType::Float)return true;
    if(source==core::PortDataType::Bool&&target==core::PortDataType::Int)return true;
    if(source==core::PortDataType::Vec2&&target==core::PortDataType::Vec3)return true;
    if(source==core::PortDataType::Vec3&&target==core::PortDataType::Vec4)return true;
    return false;
}
PortValue convertPortValue(const PortValue& value, core::PortDataType target) {
    if(value.type==target)return value;
    switch(target) {
        case core::PortDataType::Exec: return PortValue::makeDefault(target);
        case core::PortDataType::Bool: return PortValue::makeBool(value.asBool());
        case core::PortDataType::Int: return PortValue::makeInt(value.asInt());
        case core::PortDataType::Float: return PortValue::makeFloat(value.asFloat());
        case core::PortDataType::Vec2: return PortValue::makeVec2(value.asVec2());
        case core::PortDataType::Vec3: return PortValue::makeVec3(value.asVec3());
        case core::PortDataType::Vec4: return PortValue::makeVec4(value.asVec4());
        case core::PortDataType::Quaternion: return PortValue::makeQuaternion(value.asQuaternion());
        case core::PortDataType::Geometry: return PortValue::makeGeometry(value.asGeometry());
        case core::PortDataType::String: return PortValue::makeString(value.asString());
        case core::PortDataType::EntityReference: return PortValue::makeEntityId(value.asEntityId());
    }
    return PortValue::makeDefault(target);
}

} // namespace irrcry::graph
