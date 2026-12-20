#include "project/journal/DeltaPayload.h"
#include "core/Json.h"
#include <cmath>

namespace irrcry::project::journal {
namespace {
using core::json::Value;

std::vector<std::byte> toBytes(const std::string& text) {
    std::vector<std::byte> out;
    out.reserve(text.size());
    for(char c:text)out.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
    return out;
}
std::optional<Value> parseObject(const std::vector<std::byte>& payload) {
    try {
        auto root=core::json::Parser(std::string_view(reinterpret_cast<const char*>(payload.data()),payload.size())).parse();
        if(!root.isObject())return std::nullopt;
        return root;
    } catch(...) { return std::nullopt; }
}
void putVec3(Value::Array& array,const core::Vec3& v) {
    array.emplace_back(static_cast<double>(v.x));
    array.emplace_back(static_cast<double>(v.y));
    array.emplace_back(static_cast<double>(v.z));
}
bool getVec3(const Value* value,core::Vec3& out) {
    if(!value||!value->isArray()||value->array().size()!=3)return false;
    float* components[3]={&out.x,&out.y,&out.z};
    for(std::size_t i=0;i<3;++i) {
        const auto& item=value->array()[i];
        if(!item.isNumber()||!std::isfinite(item.number()))return false;
        *components[i]=static_cast<float>(item.number());
    }
    return true;
}
Value transformToObject(const core::Transform& transform) {
    Value root(Value::Object{});
    Value::Array position,rotation,scale;
    putVec3(position,transform.position);
    putVec3(rotation,transform.rotationEulerDeg);
    putVec3(scale,transform.scale);
    root["position"]=Value(std::move(position));
    root["rotationEulerDeg"]=Value(std::move(rotation));
    root["scale"]=Value(std::move(scale));
    return root;
}
std::optional<core::Transform> transformFromObject(const Value* value) {
    if(!value||!value->isObject())return std::nullopt;
    core::Transform out;
    if(!getVec3(value->get("position"),out.position))return std::nullopt;
    if(!getVec3(value->get("rotationEulerDeg"),out.rotationEulerDeg))return std::nullopt;
    if(!getVec3(value->get("scale"),out.scale))return std::nullopt;
    return out;
}
std::optional<std::uint64_t> asUint64(const Value* value) {
    if(!value||!value->isNumber()||value->number()<0||value->number()>1.0e18||std::floor(value->number())!=value->number())
        return std::nullopt;
    return static_cast<std::uint64_t>(value->number());
}
} // namespace

std::vector<std::byte> serializeTransform(const core::Transform& transform) {
    return toBytes(core::json::dump(transformToObject(transform)));
}
std::optional<core::Transform> parseTransform(const std::vector<std::byte>& payload) {
    const auto root=parseObject(payload);
    if(!root)return std::nullopt;
    // The standalone transform payload is the transform object itself (no wrapper key).
    return transformFromObject(&*root);
}

std::vector<std::byte> serializeEntityName(std::string_view name) {
    Value root(Value::Object{});
    root["name"]=Value(std::string(name));
    return toBytes(core::json::dump(root));
}
std::optional<std::string> parseEntityName(const std::vector<std::byte>& payload) {
    const auto root=parseObject(payload);
    if(!root)return std::nullopt;
    std::string name;
    if(!core::json::asString(root->get("name"),name))return std::nullopt;
    return name;
}

std::vector<std::byte> serializeEntityVisible(bool visible) {
    Value root(Value::Object{});
    root["visible"]=Value(visible);
    return toBytes(core::json::dump(root));
}
std::optional<bool> parseEntityVisible(const std::vector<std::byte>& payload) {
    const auto root=parseObject(payload);
    if(!root)return std::nullopt;
    const auto* visible=root->get("visible");
    if(!visible||!visible->isBool())return std::nullopt;
    return visible->boolean();
}

std::vector<std::byte> serializeLayerChange(std::uint64_t layerId) {
    Value root(Value::Object{});
    root["layerId"]=Value(static_cast<double>(layerId));
    return toBytes(core::json::dump(root));
}
std::optional<std::uint64_t> parseLayerChange(const std::vector<std::byte>& payload) {
    const auto root=parseObject(payload);
    if(!root)return std::nullopt;
    return asUint64(root->get("layerId"));
}

namespace {
Value materialToObject(const JournalMaterial& m) {
    Value object(Value::Object{});
    object["dr"]=Value(static_cast<double>(m.diffuseR)); object["dg"]=Value(static_cast<double>(m.diffuseG));
    object["db"]=Value(static_cast<double>(m.diffuseB)); object["da"]=Value(static_cast<double>(m.diffuseA));
    object["ar"]=Value(static_cast<double>(m.ambientR)); object["ag"]=Value(static_cast<double>(m.ambientG));
    object["ab"]=Value(static_cast<double>(m.ambientB));
    object["sr"]=Value(static_cast<double>(m.specularR)); object["sg"]=Value(static_cast<double>(m.specularG));
    object["sb"]=Value(static_cast<double>(m.specularB));
    object["er"]=Value(static_cast<double>(m.emissiveR)); object["eg"]=Value(static_cast<double>(m.emissiveG));
    object["eb"]=Value(static_cast<double>(m.emissiveB));
    object["shininess"]=Value(static_cast<double>(m.shininess));
    object["wireframe"]=Value(m.wireframe);
    object["lighting"]=Value(m.lighting);
    object["backfaceCulling"]=Value(m.backfaceCulling);
    object["transparent"]=Value(m.transparent);
    Value layers(Value::Array{}); layers.array().reserve(4);
    for(const auto& texture : m.textures) layers.array().emplace_back(texture);
    object["textures"]=std::move(layers);
    return object;
}
std::optional<JournalMaterial> objectToMaterial(const Value* node) {
    if(!node||!node->isObject())return std::nullopt;
    JournalMaterial m;
    auto channel=[&](const char* key,int& out){
        const auto* v=node->get(key);
        if(v&&v->isNumber())out=static_cast<int>(v->number());
    };
    channel("dr",m.diffuseR);channel("dg",m.diffuseG);channel("db",m.diffuseB);channel("da",m.diffuseA);
    channel("ar",m.ambientR);channel("ag",m.ambientG);channel("ab",m.ambientB);
    channel("sr",m.specularR);channel("sg",m.specularG);channel("sb",m.specularB);
    channel("er",m.emissiveR);channel("eg",m.emissiveG);channel("eb",m.emissiveB);
    if(const auto* v=node->get("shininess");v&&v->isNumber())m.shininess=static_cast<float>(v->number());
    auto flag=[&](const char* key,bool& out){
        const auto* v=node->get(key);
        if(v&&v->isBool())out=v->boolean();
    };
    flag("wireframe",m.wireframe);flag("lighting",m.lighting);
    flag("backfaceCulling",m.backfaceCulling);flag("transparent",m.transparent);
    if(const auto* layers=node->get("textures");layers&&layers->isArray())
        for(std::size_t i=0;i<4&&i<layers->array().size();++i)
            if(layers->array()[i].isString())m.textures[i]=layers->array()[i].string();
    return m;
}
} // namespace

std::vector<std::byte> serializeEntitySnapshot(const EntitySnapshot& snapshot) {
    Value root(Value::Object{});
    root["entityId"]=Value(static_cast<double>(snapshot.entityId));
    root["kind"]=Value(static_cast<double>(snapshot.kind));
    root["name"]=Value(snapshot.name);
    root["layerId"]=Value(static_cast<double>(snapshot.layerId));
    root["parentId"]=Value(static_cast<double>(snapshot.parentId));
    root["visible"]=Value(snapshot.visible);
    root["assetPath"]=Value(snapshot.assetPath);
    root["groupName"]=Value(snapshot.groupName);
    root["transform"]=transformToObject(snapshot.transform);
    if(snapshot.material)root["material"]=materialToObject(*snapshot.material);
    return toBytes(core::json::dump(root));
}
std::optional<EntitySnapshot> parseEntitySnapshot(const std::vector<std::byte>& payload) {
    const auto root=parseObject(payload);
    if(!root)return std::nullopt;
    EntitySnapshot out;
    const auto entityId=asUint64(root->get("entityId"));
    const auto kind=asUint64(root->get("kind"));
    const auto layerId=asUint64(root->get("layerId"));
    if(!entityId||!kind||*kind>0xffffffffull||!layerId)return std::nullopt;
    out.entityId=*entityId;
    out.kind=static_cast<std::uint32_t>(*kind);
    out.layerId=*layerId;
    if(const auto parentId=asUint64(root->get("parentId")))out.parentId=*parentId;
    out.material=objectToMaterial(root->get("material"));
    if(!core::json::asString(root->get("name"),out.name))return std::nullopt;
    const auto* visible=root->get("visible");
    if(visible&&visible->isBool())out.visible=visible->boolean();
    const auto* assetPath=root->get("assetPath");
    if(assetPath&&assetPath->isString())out.assetPath=assetPath->string();
    const auto* groupName=root->get("groupName");
    if(groupName&&groupName->isString())out.groupName=groupName->string();
    auto transform=transformFromObject(root->get("transform"));
    if(!transform)return std::nullopt;
    out.transform=*transform;
    return out;
}

std::vector<std::byte> serializeMaterialChange(const JournalMaterial& material) {
    return toBytes(core::json::dump(materialToObject(material)));
}
std::optional<JournalMaterial> parseMaterialChange(const std::vector<std::byte>& payload) {
    const auto root=parseObject(payload);
    if(!root)return std::nullopt;
    return objectToMaterial(&*root);
}
DeltaRecord makeMaterialRecord(std::uint64_t entityId,const JournalMaterial& material) {
    DeltaRecord record;
    record.entityId=entityId;
    record.kind=DeltaKind::Property;
    record.key=std::string(kKeyMaterial);
    record.payload=serializeMaterialChange(material);
    return record;
}

DeltaRecord makeTransformRecord(std::uint64_t entityId,const core::Transform& transform) {
    DeltaRecord record;
    record.entityId=entityId;
    record.kind=DeltaKind::Transform;
    record.key=std::string(kKeyTransform);
    record.payload=serializeTransform(transform);
    return record;
}
DeltaRecord makeNameRecord(std::uint64_t entityId,std::string_view name) {
    DeltaRecord record;
    record.entityId=entityId;
    record.kind=DeltaKind::Property;
    record.key=std::string(kKeyName);
    record.payload=serializeEntityName(name);
    return record;
}
DeltaRecord makeVisibleRecord(std::uint64_t entityId,bool visible) {
    DeltaRecord record;
    record.entityId=entityId;
    record.kind=DeltaKind::Property;
    record.key=std::string(kKeyVisible);
    record.payload=serializeEntityVisible(visible);
    return record;
}
DeltaRecord makeLayerRecord(std::uint64_t entityId,std::uint64_t layerId) {
    DeltaRecord record;
    record.entityId=entityId;
    record.kind=DeltaKind::Layer;
    record.key=std::string(kKeyLayer);
    record.payload=serializeLayerChange(layerId);
    return record;
}
DeltaRecord makeEntityCreateRecord(const EntitySnapshot& snapshot) {
    DeltaRecord record;
    record.entityId=snapshot.entityId;
    record.kind=DeltaKind::Custom;
    record.key=std::string(kKeyEntityCreate);
    record.payload=serializeEntitySnapshot(snapshot);
    return record;
}
DeltaRecord makeEntityDeleteRecord(std::uint64_t entityId) {
    DeltaRecord record;
    record.entityId=entityId;
    record.kind=DeltaKind::DeleteEntity;
    return record;
}

} // namespace irrcry::project::journal
