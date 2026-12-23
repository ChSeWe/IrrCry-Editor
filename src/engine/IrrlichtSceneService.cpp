#include "engine/IrrlichtSceneService.h"
#include "core/Utf8Path.h"
#include <filesystem>
#include "engine/MiniXmlParser.h"
#include "core/CVarSystem.h"
#include "core/Logger.h"
#include "core/UnityWorkflowSystem.h"
#include "core/Json.h"
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
#include "level/Elbin.h"
#include <iterator>
#endif

#include <irrlicht.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <random>
#include <array>
#include <type_traits>
#include <utility>
#include <unordered_set>

namespace irrcry::engine {

namespace {
std::string serializeBehaviorBlackboard(const authoring::behavior::Blackboard& board) {
    using J = core::json::Value;
    J::Object root;
    for (const auto& [key, value] : board) {
        J::Object entry;
        std::visit([&](const auto& v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, bool>) { entry["type"]="bool"; entry["value"]=v; }
            else if constexpr (std::is_same_v<T, double>) { entry["type"]="double"; entry["value"]=v; }
            else if constexpr (std::is_same_v<T, std::int64_t>) { entry["type"]="int64"; entry["value"]=double(v); }
            else if constexpr (std::is_same_v<T, std::string>) { entry["type"]="string"; entry["value"]=v; }
            else { entry["type"]="vec3"; entry["value"]=J::Array{v.x,v.y,v.z}; }
        }, value);
        root[key]=std::move(entry);
    }
    return core::json::dump(J(std::move(root)));
}
bool parseBehaviorBlackboard(std::string_view json, authoring::behavior::Blackboard& out) {
    try {
        const auto root=core::json::Parser(json).parse(); if(!root.isObject()) return false;
        authoring::behavior::Blackboard temp;
        for(const auto&[key,entry]:root.object()) {
            const auto* type=entry.get("type"); const auto* value=entry.get("value");
            if(!type||!type->isString()||!value) return false;
            if(type->string()=="bool"&&value->isBool()) temp[key]=value->boolean();
            else if(type->string()=="double"&&value->isNumber()) temp[key]=value->number();
            else if(type->string()=="int64"&&value->isNumber()&&std::floor(value->number())==value->number()) temp[key]=static_cast<std::int64_t>(value->number());
            else if(type->string()=="string"&&value->isString()) temp[key]=value->string();
            else if(type->string()=="vec3"&&value->isArray()&&value->array().size()==3&&value->array()[0].isNumber()&&value->array()[1].isNumber()&&value->array()[2].isNumber()) temp[key]=core::Vec3{float(value->array()[0].number()),float(value->array()[1].number()),float(value->array()[2].number())};
            else return false;
        }
        out=std::move(temp); return true;
    } catch(...) { return false; }
}
constexpr irr::s32 kPickableIdMask = 0x00000001;
constexpr irr::s32 kNonPickableId  = 0;

std::string escapeXml(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char ch : input) {
        switch (ch) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default:   out.push_back(ch); break;
        }
    }
    return out;
}

std::uint64_t parseU64(const std::string& s) {
    std::uint64_t v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

int parseInt(const std::string& s, int fallback = 0) {
    try {
        return std::stoi(s);
    } catch (...) {
        return fallback;
    }
}

float parseFloat(const std::string& s, float fallback = 0.0f) {
    try {
        return std::stof(s);
    } catch (...) {
        return fallback;
    }
}

bool parseBool(const std::string& s, bool fallback = false) {
    if (s == "1" || s == "true" || s == "True") return true;
    if (s == "0" || s == "false" || s == "False") return false;
    return fallback;
}

EntityKind parseEntityKind(const std::string& s) {
    if (s == "Cube")            return EntityKind::Cube;
    if (s == "Sphere")          return EntityKind::Sphere;
    if (s == "PointLight")      return EntityKind::PointLight;
    if (s == "Cylinder")        return EntityKind::Cylinder;
    if (s == "Plane")           return EntityKind::Plane;
    if (s == "WaterVolume")     return EntityKind::WaterVolume;
    if (s == "ParticleEmitter") return EntityKind::ParticleEmitter;
    if (s == "Decal")           return EntityKind::Decal;
    if (s == "MeshAsset")       return EntityKind::MeshAsset;
    return EntityKind::Empty;
}

using detail::MiniXmlParser;
using detail::XmlElement;

MaterialParams defaultMaterialForKind(EntityKind kind) {
    MaterialParams m;
    switch (kind) {
        case EntityKind::Cube:
            m.diffuseR = 217; m.diffuseG = 119; m.diffuseB = 36;
            m.ambientR = 140; m.ambientG = 78;  m.ambientB = 26;
            break;
        case EntityKind::Sphere:
            m.diffuseR = 76; m.diffuseG = 154; m.diffuseB = 206;
            m.ambientR = 46; m.ambientG = 92;  m.ambientB = 128;
            break;
        case EntityKind::Cylinder:
            m.diffuseR = 165; m.diffuseG = 178; m.diffuseB = 194;
            m.ambientR = 96;  m.ambientG = 104; m.ambientB = 118;
            break;
        case EntityKind::Plane:
            m.diffuseR = 110; m.diffuseG = 118; m.diffuseB = 128;
            m.ambientR = 64;  m.ambientG = 70;  m.ambientB = 78;
            break;
        case EntityKind::WaterVolume:
            m.diffuseR = 38; m.diffuseG = 125; m.diffuseB = 195; m.diffuseA = 175;
            m.ambientR = 24; m.ambientG = 85;  m.ambientB = 135;
            m.specularR = 255; m.specularG = 255; m.specularB = 255;
            m.shininess = 96.0f;
            m.transparent = true;
            break;
        case EntityKind::Decal:
            m.diffuseR = 34; m.diffuseG = 34; m.diffuseB = 38;
            m.ambientR = 24; m.ambientG = 24; m.ambientB = 28;
            break;
        case EntityKind::MeshAsset:
            m.diffuseR = 190; m.diffuseG = 145; m.diffuseB = 96;
            m.ambientR = 110; m.ambientG = 84;  m.ambientB = 56;
            break;
        default:
            break;
    }
    return m;
}

float distanceBetweenRayAndSegment(
    const irr::core::vector3df& rayOrigin,
    const irr::core::vector3df& rayDir,
    const irr::core::vector3df& segA,
    const irr::core::vector3df& segB
) {
    const irr::core::vector3df u = rayDir;
    const irr::core::vector3df v = segB - segA;
    const irr::core::vector3df w = rayOrigin - segA;

    const float a = u.dotProduct(u);
    const float b = u.dotProduct(v);
    const float c = v.dotProduct(v);
    const float d = u.dotProduct(w);
    const float e = v.dotProduct(w);
    const float D = a * c - b * b;

    float sc = 0.0f;
    float tc = 0.0f;
    if (D < 1e-6f) {
        tc = (c > 1e-6f) ? std::clamp(e / c, 0.0f, 1.0f) : 0.0f;
    } else {
        sc = std::max(0.0f, (b * e - c * d) / D);
        tc = std::clamp((a * e - b * d) / D, 0.0f, 1.0f);
        sc = std::max(0.0f, (tc * b - d) / std::max(1e-6f, a));
    }

    const irr::core::vector3df dP = w + (u * sc) - (v * tc);
    return dP.getLength();
}

void writeEntityXml(
    std::ostringstream& oss,
    const SceneEntityRecord& rec,
    const core::ComponentRegistry& comps,
    int indent
) {
    const std::string pad(static_cast<std::size_t>(indent), ' ');
    oss << pad << "<Entity id=\"" << rec.id.value << "\""
        << " layerId=\"" << rec.layerId.value << "\""
        << " parentId=\"" << rec.parentId.value << "\""
        << " kind=\"" << toString(rec.kind) << "\""
        << " name=\"" << escapeXml(rec.name) << "\""
        << " group=\"" << escapeXml(rec.groupName) << "\""
        << " assetPath=\"" << escapeXml(rec.assetPath) << "\""
        << " visible=\"" << (rec.visible ? 1 : 0) << "\""
        << " px=\"" << rec.transform.position.x << "\" py=\"" << rec.transform.position.y << "\" pz=\"" << rec.transform.position.z << "\""
        << " rx=\"" << rec.transform.rotationEulerDeg.x << "\" ry=\"" << rec.transform.rotationEulerDeg.y << "\" rz=\"" << rec.transform.rotationEulerDeg.z << "\""
        << " sx=\"" << rec.transform.scale.x << "\" sy=\"" << rec.transform.scale.y << "\" sz=\"" << rec.transform.scale.z << "\">\n";

    const auto& m = rec.material;
    oss << pad << "  <Material dr=\"" << m.diffuseR << "\" dg=\"" << m.diffuseG << "\" db=\"" << m.diffuseB << "\" da=\"" << m.diffuseA << "\""
        << " ar=\"" << m.ambientR << "\" ag=\"" << m.ambientG << "\" ab=\"" << m.ambientB << "\""
        << " sr=\"" << m.specularR << "\" sg=\"" << m.specularG << "\" sb=\"" << m.specularB << "\""
        << " er=\"" << m.emissiveR << "\" eg=\"" << m.emissiveG << "\" eb=\"" << m.emissiveB << "\""
        << " shininess=\"" << m.shininess << "\""
        << " wireframe=\"" << (m.wireframe ? 1 : 0) << "\""
        << " lighting=\"" << (m.lighting ? 1 : 0) << "\""
        << " cull=\"" << (m.backfaceCulling ? 1 : 0) << "\""
        << " transparent=\"" << (m.transparent ? 1 : 0) << "\""
        << " texture=\"" << escapeXml(m.texturePath) << "\""
        << " t1=\"" << escapeXml(m.texturePaths[1]) << "\""
        << " t2=\"" << escapeXml(m.texturePaths[2]) << "\""
        << " t3=\"" << escapeXml(m.texturePaths[3]) << "\" />\n";

    const auto entComps = comps.componentsForEntity(rec.id);
    if (!entComps.empty()) {
        oss << pad << "  <Components>\n";
        for (const auto& c : entComps) {
            oss << pad << "    <Component kind=\"" << core::toString(c->kind()) << "\" enabled=\"" << (c->enabled ? 1 : 0) << "\"";
            if (auto* rb = dynamic_cast<core::RigidBodyComponent*>(c.get())) {
                oss << " mass=\"" << rb->mass << "\" static=\"" << (rb->isStatic ? 1 : 0)
                    << "\" gravity=\"" << (rb->useGravity ? 1 : 0) << "\" restitution=\"" << rb->restitution
                    << "\" hx=\"" << rb->halfExtents.x << "\" hy=\"" << rb->halfExtents.y << "\" hz=\"" << rb->halfExtents.z << "\"";
            } else if (auto* tv = dynamic_cast<core::TriggerVolumeComponent*>(c.get())) {
                oss << " eventName=\"" << escapeXml(tv->eventName)
                    << "\" hx=\"" << tv->halfExtents.x << "\" hy=\"" << tv->halfExtents.y << "\" hz=\"" << tv->halfExtents.z << "\"";
            } else if (auto* as = dynamic_cast<core::AudioSourceComponent*>(c.get())) {
                oss << " audioTrigger=\"" << escapeXml(as->audioTrigger)
                    << "\" volume=\"" << as->volume << "\" maxDistance=\"" << as->maxDistance
                    << "\" occlusion=\"" << (as->occlusionEnabled ? 1 : 0) << "\"";
            } else if (auto* ai = dynamic_cast<core::AIBehaviorComponent*>(c.get())) {
                oss << " bt=\"" << escapeXml(ai->behaviorTreeName)
                    << "\" speed=\"" << ai->moveSpeed << "\" tx=\"" << ai->patrolTarget.x
                    << "\" ty=\"" << ai->patrolTarget.y << "\" tz=\"" << ai->patrolTarget.z << "\"";
            } else if (auto* cw = dynamic_cast<core::ClothWindComponent*>(c.get())) {
                oss << " sensitivity=\"" << cw->windSensitivity << "\" damping=\"" << cw->damping << "\"";
            }
            oss << " />\n";
        }
        oss << pad << "  </Components>\n";
    }
    oss << pad << "</Entity>\n";
}

void parseEntityComponents(
    const XmlElement& compsElem,
    core::EntityId entityId,
    core::ComponentRegistry& registry
) {
    for (const auto& ce : compsElem.children) {
        if (ce.tag != "Component") continue;
        const std::string kindStr = ce.attrs.contains("kind") ? ce.attrs.at("kind") : "";
        const bool enabled = ce.attrs.contains("enabled") ? parseBool(ce.attrs.at("enabled"), true) : true;

        if (kindStr == "RigidBody") {
            auto* rb = registry.addComponent<core::RigidBodyComponent>(entityId);
            rb->enabled = enabled;
            if (ce.attrs.contains("mass")) rb->mass = parseFloat(ce.attrs.at("mass"), 10.0f);
            if (ce.attrs.contains("static")) rb->isStatic = parseBool(ce.attrs.at("static"), false);
            if (ce.attrs.contains("gravity")) rb->useGravity = parseBool(ce.attrs.at("gravity"), true);
            if (ce.attrs.contains("restitution")) rb->restitution = parseFloat(ce.attrs.at("restitution"), 0.25f);
            if (ce.attrs.contains("hx")) rb->halfExtents.x = parseFloat(ce.attrs.at("hx"), 1.0f);
            if (ce.attrs.contains("hy")) rb->halfExtents.y = parseFloat(ce.attrs.at("hy"), 1.0f);
            if (ce.attrs.contains("hz")) rb->halfExtents.z = parseFloat(ce.attrs.at("hz"), 1.0f);
        } else if (kindStr == "TriggerVolume") {
            auto* tv = registry.addComponent<core::TriggerVolumeComponent>(entityId);
            tv->enabled = enabled;
            if (ce.attrs.contains("eventName")) tv->eventName = ce.attrs.at("eventName");
            if (ce.attrs.contains("hx")) tv->halfExtents.x = parseFloat(ce.attrs.at("hx"), 2.0f);
            if (ce.attrs.contains("hy")) tv->halfExtents.y = parseFloat(ce.attrs.at("hy"), 2.0f);
            if (ce.attrs.contains("hz")) tv->halfExtents.z = parseFloat(ce.attrs.at("hz"), 2.0f);
        } else if (kindStr == "AudioSource") {
            auto* as = registry.addComponent<core::AudioSourceComponent>(entityId);
            as->enabled = enabled;
            if (ce.attrs.contains("audioTrigger")) as->audioTrigger = ce.attrs.at("audioTrigger");
            if (ce.attrs.contains("volume")) as->volume = parseFloat(ce.attrs.at("volume"), 0.85f);
            if (ce.attrs.contains("maxDistance")) as->maxDistance = parseFloat(ce.attrs.at("maxDistance"), 35.0f);
            if (ce.attrs.contains("occlusion")) as->occlusionEnabled = parseBool(ce.attrs.at("occlusion"), true);
        } else if (kindStr == "AIBehavior") {
            auto* ai = registry.addComponent<core::AIBehaviorComponent>(entityId);
            ai->enabled = enabled;
            if (ce.attrs.contains("bt")) ai->behaviorTreeName = ce.attrs.at("bt");
            if (ce.attrs.contains("speed")) ai->moveSpeed = parseFloat(ce.attrs.at("speed"), 3.5f);
            if (ce.attrs.contains("tx")) ai->patrolTarget.x = parseFloat(ce.attrs.at("tx"), 6.0f);
            if (ce.attrs.contains("ty")) ai->patrolTarget.y = parseFloat(ce.attrs.at("ty"), 1.0f);
            if (ce.attrs.contains("tz")) ai->patrolTarget.z = parseFloat(ce.attrs.at("tz"), 6.0f);
        } else if (kindStr == "ClothWind") {
            auto* cw = registry.addComponent<core::ClothWindComponent>(entityId);
            cw->enabled = enabled;
            if (ce.attrs.contains("sensitivity")) cw->windSensitivity = parseFloat(ce.attrs.at("sensitivity"), 1.0f);
            if (ce.attrs.contains("damping")) cw->damping = parseFloat(ce.attrs.at("damping"), 0.4f);
        }
    }
}

MaterialParams parseMaterialElement(const XmlElement& me, EntityKind kind) {
    MaterialParams m = defaultMaterialForKind(kind);
    if (me.attrs.contains("dr")) m.diffuseR = parseInt(me.attrs.at("dr"), m.diffuseR);
    if (me.attrs.contains("dg")) m.diffuseG = parseInt(me.attrs.at("dg"), m.diffuseG);
    if (me.attrs.contains("db")) m.diffuseB = parseInt(me.attrs.at("db"), m.diffuseB);
    if (me.attrs.contains("da")) m.diffuseA = parseInt(me.attrs.at("da"), m.diffuseA);
    if (me.attrs.contains("ar")) m.ambientR = parseInt(me.attrs.at("ar"), m.ambientR);
    if (me.attrs.contains("ag")) m.ambientG = parseInt(me.attrs.at("ag"), m.ambientG);
    if (me.attrs.contains("ab")) m.ambientB = parseInt(me.attrs.at("ab"), m.ambientB);
    if (me.attrs.contains("sr")) m.specularR = parseInt(me.attrs.at("sr"), m.specularR);
    if (me.attrs.contains("sg")) m.specularG = parseInt(me.attrs.at("sg"), m.specularG);
    if (me.attrs.contains("sb")) m.specularB = parseInt(me.attrs.at("sb"), m.specularB);
    if (me.attrs.contains("er")) m.emissiveR = parseInt(me.attrs.at("er"), m.emissiveR);
    if (me.attrs.contains("eg")) m.emissiveG = parseInt(me.attrs.at("eg"), m.emissiveG);
    if (me.attrs.contains("eb")) m.emissiveB = parseInt(me.attrs.at("eb"), m.emissiveB);
    if (me.attrs.contains("shininess")) m.shininess = parseFloat(me.attrs.at("shininess"), m.shininess);
    if (me.attrs.contains("wireframe")) m.wireframe = parseBool(me.attrs.at("wireframe"), m.wireframe);
    if (me.attrs.contains("lighting")) m.lighting = parseBool(me.attrs.at("lighting"), m.lighting);
    if (me.attrs.contains("cull")) m.backfaceCulling = parseBool(me.attrs.at("cull"), m.backfaceCulling);
    if (me.attrs.contains("transparent")) m.transparent = parseBool(me.attrs.at("transparent"), m.transparent);
    if (me.attrs.contains("texture")) m.texturePath = me.attrs.at("texture");
    if (me.attrs.contains("t1")) m.texturePaths[1] = me.attrs.at("t1");
    if (me.attrs.contains("t2")) m.texturePaths[2] = me.attrs.at("t2");
    if (me.attrs.contains("t3")) m.texturePaths[3] = me.attrs.at("t3");
    return m;
}

} // namespace

IrrlichtSceneService::~IrrlichtSceneService() {
    detachIrrlicht();
}

void IrrlichtSceneService::attachIrrlicht(
    irr::scene::ISceneManager* smgr,
    irr::video::IVideoDriver* driver
) {
    m_smgr = smgr;
    m_driver = driver;
    m_terrain.attachIrrlicht(smgr, driver);
    applyEnvironment(m_environment);
}

void IrrlichtSceneService::detachIrrlicht() {
    m_terrain.detachIrrlicht();
    m_entityToNode.clear();
    m_nodeToEntity.clear();
    m_smgr = nullptr;
    m_driver = nullptr;
}

void IrrlichtSceneService::clearScene() {
    if (m_smgr != nullptr) {
        for (const auto& [id, node] : m_entityToNode) {
            (void)id;
            if (node != nullptr) {
                node->remove();
            }
        }
    }

    m_entityToNode.clear();
    m_nodeToEntity.clear();
    m_entities.clear();
    m_entityOrder.clear();
    m_layers.clear();
    m_layerOrder.clear();
    m_components.clear();
    m_physics.reset();
    m_ai.reset();
    m_audio.stopAll();
    m_trackView.clear();
    m_levelEvents.clear();
    m_levelGuid = assetfmt::Guid{};

    m_defaultLayerId = {};
    m_demoCubeId = {};
    m_entityRegistry.clear();
    m_nextLayerNumericId = 1;
}

void IrrlichtSceneService::populateDefaultScene() {
    if (!isAttached()) {
        return;
    }

    clearScene();

    m_terrain.resetFlat(0.0f);
    m_terrain.setVisible(false);

    m_defaultLayerId = createLayer("Main");
    const core::LayerId lightingLayer = createLayer("Lighting");
    const core::LayerId gameplayLayer = createLayer("Gameplay");

    core::Transform cubeTf;
    cubeTf.position = {0.0f, 1.0f, 0.0f};
    m_demoCubeId = createEntity(EntityKind::Cube, "TestCube_M1", m_defaultLayerId, cubeTf);
    if (auto* rb = m_components.addComponent<core::RigidBodyComponent>(m_demoCubeId)) {
        rb->isStatic = true;
        rb->useGravity = false;
    }

    core::Transform sphereTf;
    sphereTf.position = {-4.5f, 4.0f, 2.0f};
    const core::EntityId physSphere = createEntity(EntityKind::Sphere, "PhysicsSphere", gameplayLayer, sphereTf);
    if (auto* rb = m_components.addComponent<core::RigidBodyComponent>(physSphere)) {
        rb->mass = 6.0f;
        rb->isStatic = false;
        rb->useGravity = true;
        rb->restitution = 0.55f;
    }

    core::Transform aiTf;
    aiTf.position = {5.5f, 1.0f, -4.5f};
    const core::EntityId aiAgent = createEntity(EntityKind::Cylinder, "AI_PatrolUnit", gameplayLayer, aiTf);
    if (auto* ai = m_components.addComponent<core::AIBehaviorComponent>(aiAgent)) {
        ai->moveSpeed = 3.2f;
        ai->patrolTarget = {5.5f, 1.0f, 5.5f};
    }

    core::Transform trigTf;
    trigTf.position = {5.5f, 1.0f, 4.0f};
    const core::EntityId trigVol = createEntity(EntityKind::Empty, "ZoneTrigger_01", gameplayLayer, trigTf);
    if (auto* tv = m_components.addComponent<core::TriggerVolumeComponent>(trigVol)) {
        tv->eventName = "OnTrigger";
        tv->halfExtents = {2.2f, 2.0f, 2.2f};
    }

    core::Transform keyLightTf;
    keyLightTf.position = {10.0f, 14.0f, -10.0f};
    createEntity(EntityKind::PointLight, "KeyLight", lightingLayer, keyLightTf);

    core::Transform fillLightTf;
    fillLightTf.position = {-10.0f, 6.0f, 12.0f};
    createEntity(EntityKind::PointLight, "FillLight", lightingLayer, fillLightTf);

    applyEnvironment(m_environment);
    rebuildAINavMesh();
    core::Logger::instance().info("Default IrrCry Editor scene populated (Main, Lighting, Gameplay layers).");
}

core::LayerId IrrlichtSceneService::createLayer(const std::string& name, core::LayerId forcedId) {
    core::LayerId id = forcedId;
    if (!id.isValid()) {
        id = core::LayerId{m_nextLayerNumericId++};
    } else if (id.value >= m_nextLayerNumericId) {
        m_nextLayerNumericId = id.value + 1;
    }

    if (m_layers.contains(id)) {
        return id;
    }

    SceneLayer layer;
    layer.id = id;
    layer.name = name.empty() ? ("Layer_" + std::to_string(id.value)) : name;
    layer.visible = true;
    layer.frozen = false;

    m_layers.emplace(id, layer);
    m_layerOrder.push_back(id);
    if (!m_defaultLayerId.isValid()) {
        m_defaultLayerId = id;
    }
    return id;
}

bool IrrlichtSceneService::setLayerVisible(core::LayerId layerId, bool visible) {
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) return false;
    it->second.visible = visible;
    for (const auto& [entId, record] : m_entities) {
        (void)entId;
        if (record.layerId == layerId) {
            applyVisibilityToNode(record);
        }
    }
    return true;
}

bool IrrlichtSceneService::setLayerFrozen(core::LayerId layerId, bool frozen) {
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) return false;
    it->second.frozen = frozen;
    return true;
}

std::optional<SceneLayer> IrrlichtSceneService::getLayer(core::LayerId layerId) const {
    auto it = m_layers.find(layerId);
    if (it == m_layers.end()) return std::nullopt;
    return it->second;
}

std::vector<SceneLayer> IrrlichtSceneService::layers() const {
    std::vector<SceneLayer> result;
    result.reserve(m_layerOrder.size());
    for (const core::LayerId id : m_layerOrder) {
        if (auto it = m_layers.find(id); it != m_layers.end()) {
            result.push_back(it->second);
        }
    }
    return result;
}

core::EntityId IrrlichtSceneService::createEntity(
    EntityKind kind,
    const std::string& name,
    core::LayerId layerId,
    const core::Transform& transform,
    bool visible,
    core::EntityId forcedId,
    const std::string& assetPath,
    const std::string& groupName
) {
    if (!isAttached()) return {};

    core::LayerId targetLayer = layerId;
    if (!targetLayer.isValid() || !m_layers.contains(targetLayer)) {
        if (!m_defaultLayerId.isValid()) {
            m_defaultLayerId = createLayer("Main");
        }
        targetLayer = m_defaultLayerId;
    }

    core::EntityId entityId = forcedId;
    if (!entityId.isValid()) {
        entityId = m_entityRegistry.create();
    } else {
        if (m_entities.contains(entityId)) return entityId;
        if (!m_entityRegistry.adopt(entityId)) return {};
    }
    if (!entityId.isValid()) return {};

    SceneEntityRecord record;
    record.id = entityId;
    record.layerId = targetLayer;
    record.parentId = {};
    record.kind = kind;
    record.name = name.empty() ? (toString(kind) + "_" + std::to_string(entityId.value)) : name;
    record.groupName = groupName;
    record.assetPath = assetPath;
    record.visible = visible;
    record.transform = transform;
    record.material = defaultMaterialForKind(kind);

    irr::scene::ISceneNode* node = spawnIrrlichtNode(record);
    if (node == nullptr) {
        (void)m_entityRegistry.destroy(entityId);
        return {};
    }

    m_entities.emplace(entityId, record);
    m_entityOrder.push_back(entityId);
    m_entityToNode.emplace(entityId, node);
    m_nodeToEntity.emplace(node, entityId);

    applyTransformToNode(node, record.transform);
    applyMaterialToNode(node, record.material);
    applyVisibilityToNode(record);

    return entityId;
}

bool IrrlichtSceneService::destroyEntity(core::EntityId entityId) {
    m_animationPlayback.erase(entityId);
    auto entIt = m_entities.find(entityId);
    if (entIt == m_entities.end()) return false;

    // Irrlicht removes a node's complete subtree. Remove logical descendants first
    // so component/entity registries never retain pointers to destroyed scene nodes.
    const auto childIds = getEntityChildren(entityId);
    for (const auto childId : childIds) (void)destroyEntity(childId);

    if (auto nodeIt = m_entityToNode.find(entityId); nodeIt != m_entityToNode.end()) {
        irr::scene::ISceneNode* node = nodeIt->second;
        if (node != nullptr) {
            std::erase_if(m_nodeToEntity, [entityId](const auto& pair) {
                return pair.second == entityId;
            });
            node->remove();
        }
        m_entityToNode.erase(nodeIt);
    }

    m_components.removeAllForEntity(entityId);
    (void)m_entityRegistry.destroy(entityId);
    std::erase(m_entityOrder, entityId);
    m_entities.erase(entIt);
    return true;
}

bool IrrlichtSceneService::restoreEntity(const SceneEntityRecord& snapshot) {
    if (!snapshot.id.isValid() || m_entities.contains(snapshot.id)) return false;
    const core::EntityId created = createEntity(
        snapshot.kind,
        snapshot.name,
        snapshot.layerId,
        snapshot.transform,
        snapshot.visible,
        snapshot.id,
        snapshot.assetPath,
        snapshot.groupName
    );
    if (created == snapshot.id) {
        setEntityMaterial(created, snapshot.material);
        if (snapshot.parentId.isValid() && !setEntityParent(created, snapshot.parentId)) {
            (void)destroyEntity(created);
            return false;
        }
        return true;
    }
    return false;
}

bool IrrlichtSceneService::setEntityName(core::EntityId entityId, const std::string& name) {
    auto it = m_entities.find(entityId);
    if (it == m_entities.end()) return false;
    it->second.name = name;
    if (auto nodeIt = m_entityToNode.find(entityId); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        nodeIt->second->setName(name.c_str());
    }
    return true;
}

bool IrrlichtSceneService::setEntityVisible(core::EntityId entityId, bool visible) {
    auto it = m_entities.find(entityId);
    if (it == m_entities.end()) return false;
    it->second.visible = visible;
    applyVisibilityToNode(it->second);
    return true;
}

bool IrrlichtSceneService::setEntityTransform(core::EntityId entityId, const core::Transform& transform) {
    auto it = m_entities.find(entityId);
    if (it == m_entities.end()) return false;
    it->second.transform = transform;
    if (auto nodeIt = m_entityToNode.find(entityId); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        applyTransformToNode(nodeIt->second, transform);
    }
    return true;
}

bool IrrlichtSceneService::setEntityParent(core::EntityId childId, core::EntityId parentId) {
    auto child = m_entities.find(childId);
    if (child == m_entities.end()) return false;
    if (parentId.isValid() && !m_entities.contains(parentId)) return false;
    if (childId == parentId) return false;

    // Walk the proposed parent's ancestry to prevent cycles before touching Irrlicht.
    core::EntityId ancestor = parentId;
    std::size_t visited = 0;
    while (ancestor.isValid()) {
        if (ancestor == childId) return false;
        const auto it = m_entities.find(ancestor);
        if (it == m_entities.end()) return false;
        ancestor = it->second.parentId;
        if (++visited > m_entities.size()) return false; // defensive against corrupted state.
    }

    auto nodeIt = m_entityToNode.find(childId);
    if (nodeIt == m_entityToNode.end() || nodeIt->second == nullptr || m_smgr == nullptr) return false;
    irr::scene::ISceneNode* parentNode = m_smgr->getRootSceneNode();
    if (parentId.isValid()) {
        const auto parentNodeIt = m_entityToNode.find(parentId);
        if (parentNodeIt == m_entityToNode.end() || parentNodeIt->second == nullptr) return false;
        parentNode = parentNodeIt->second;
    }
    if (nodeIt->second == parentNode) return false;

    nodeIt->second->setParent(parentNode);
    nodeIt->second->updateAbsolutePosition();
    child->second.parentId = parentId;
    applyVisibilityToNode(child->second);
    return true;
}

bool IrrlichtSceneService::clearEntityParent(core::EntityId childId) {
    return setEntityParent(childId, {});
}

std::optional<core::EntityId> IrrlichtSceneService::getEntityParent(core::EntityId childId) const {
    const auto it = m_entities.find(childId);
    if (it == m_entities.end() || !it->second.parentId.isValid()) return std::nullopt;
    return it->second.parentId;
}

std::vector<core::EntityId> IrrlichtSceneService::getEntityChildren(core::EntityId parentId) const {
    std::vector<core::EntityId> result;
    if (!parentId.isValid()) return result;
    for (const auto& [id, record] : m_entities) {
        if (record.parentId == parentId) result.push_back(id);
    }
    std::sort(result.begin(), result.end(), [](core::EntityId a, core::EntityId b) {
        return a.value < b.value;
    });
    return result;
}

bool IrrlichtSceneService::setEntityLayer(core::EntityId entityId, core::LayerId layerId) {
    auto entIt = m_entities.find(entityId);
    if (entIt == m_entities.end() || !m_layers.contains(layerId)) return false;
    entIt->second.layerId = layerId;
    applyVisibilityToNode(entIt->second);
    return true;
}

bool IrrlichtSceneService::setEntityGroup(core::EntityId entityId, const std::string& groupName) {
    auto it = m_entities.find(entityId);
    if (it == m_entities.end()) return false;
    it->second.groupName = groupName;
    return true;
}

bool IrrlichtSceneService::playEntityAnimation(core::EntityId entityId, const std::string& clipName, float speed, bool loop) {
    const auto nodeIt = m_entityToNode.find(entityId);
    if (nodeIt == m_entityToNode.end() || nodeIt->second == nullptr || clipName.empty() || !std::isfinite(speed) || speed <= 0.0f)
        return false;
    auto* animated = dynamic_cast<irr::scene::IAnimatedMeshSceneNode*>(nodeIt->second);
    if (animated == nullptr || animated->getMesh() == nullptr || animated->getMesh()->getFrameCount() <= 0)
        return false;

    // Irrlicht resolves named MD2 clips directly. For other animated mesh
    // formats, the portable fallback is the complete imported frame range.
    bool namedClip = false;
    if (animated->getMesh()->getMeshType() == irr::scene::EAMT_MD2)
        namedClip = animated->setMD2Animation(clipName.c_str());
    if (!namedClip) {
        const irr::s32 last = animated->getMesh()->getFrameCount() - 1;
        if (last < 1) return false;
        animated->setFrameLoop(0, last);
    }
    animated->setLoopMode(loop);
    animated->setAnimationSpeed(speed);
    AnimationPlaybackState state;
    if (const auto previous = m_animationPlayback.find(entityId); previous != m_animationPlayback.end())
        state.notifies = std::move(previous->second.notifies);
    // Optional sidecar makes notify authoring data-driven and keeps it next to
    // the imported mesh: <mesh-path>.animnotify.json.
    if (state.notifies.empty()) {
        const auto record = m_entities.find(entityId);
        if (record != m_entities.end() && !record->second.assetPath.empty()) {
            std::ifstream sidecar(record->second.assetPath + ".animnotify.json", std::ios::binary);
            if (sidecar) {
                try {
                    const std::string source((std::istreambuf_iterator<char>(sidecar)), std::istreambuf_iterator<char>());
                    const auto root = core::json::Parser(source).parse();
                    const auto* clips = root.get("clips");
                    const auto* entries = clips ? clips->get(clipName) : nullptr;
                    if (entries && entries->isArray() && entries->array().size() <= 10000) {
                        for (const auto& entry : entries->array()) {
                            const auto* frameValue = entry.get("frame");
                            const auto* nameValue = entry.get("name");
                            if (!frameValue || !frameValue->isNumber() || !nameValue || !nameValue->isString()) continue;
                            const double frameNumber = frameValue->number();
                            if (frameNumber < 0.0 || frameNumber > 10000000.0 || std::floor(frameNumber) != frameNumber) continue;
                            AnimationNotify notify;
                            notify.frame = static_cast<int>(frameNumber);
                            notify.name = nameValue->string();
                            if (const auto* payloadValue = entry.get("payload"); payloadValue && payloadValue->isString())
                                notify.payload = payloadValue->string();
                            if (!notify.name.empty()) state.notifies.push_back(std::move(notify));
                        }
                    }
                } catch (const std::exception& error) {
                    core::Logger::instance().warn(std::string("Invalid animation notify sidecar: ") + error.what());
                }
            }
        }
    }
    std::sort(state.notifies.begin(), state.notifies.end(), [](const AnimationNotify& a, const AnimationNotify& b) { return a.frame < b.frame; });
    state.clip = clipName;
    state.startFrame = static_cast<int>(animated->getFrameNr());
    state.endFrame = namedClip ? static_cast<int>(animated->getEndFrame()) : animated->getMesh()->getFrameCount() - 1;
    state.loop = loop;
    state.previousFrame = static_cast<int>(animated->getFrameNr());
    while (state.nextNotify < state.notifies.size() && state.notifies[state.nextNotify].frame <= state.previousFrame) {
        const auto& notify = state.notifies[state.nextNotify++];
        if (notify.frame == state.previousFrame && m_animationNotifyCallback)
            m_animationNotifyCallback(entityId, notify.name, notify.payload);
    }
    m_animationPlayback[entityId] = std::move(state);
    if (m_animationNotifyCallback) m_animationNotifyCallback(entityId, "AnimationStarted", clipName);
    return true;
}

bool IrrlichtSceneService::stopEntityAnimation(core::EntityId entityId) {
    const auto nodeIt = m_entityToNode.find(entityId);
    if (nodeIt == m_entityToNode.end() || nodeIt->second == nullptr) return false;
    auto* animated = dynamic_cast<irr::scene::IAnimatedMeshSceneNode*>(nodeIt->second);
    if (animated == nullptr) return false;
    animated->setLoopMode(false);
    animated->setAnimationSpeed(0.0f);
    const auto stateIt = m_animationPlayback.find(entityId);
    if (stateIt != m_animationPlayback.end()) {
        if (m_animationNotifyCallback) m_animationNotifyCallback(entityId, "AnimationStopped", stateIt->second.clip);
        m_animationPlayback.erase(stateIt);
    }
    return true;
}

bool IrrlichtSceneService::setEntityAnimationNotifies(core::EntityId entityId, std::vector<AnimationNotify> notifies) {
    if (m_entityToNode.find(entityId) == m_entityToNode.end()) return false;
    std::sort(notifies.begin(), notifies.end(), [](const AnimationNotify& a, const AnimationNotify& b) { return a.frame < b.frame; });
    for (const auto& notify : notifies) if (notify.frame < 0 || notify.name.empty()) return false;
    auto& state = m_animationPlayback[entityId];
    state.notifies = std::move(notifies);
    state.nextNotify = 0;
    return true;
}

void IrrlichtSceneService::tickEntityAnimations() {
    for (auto it = m_animationPlayback.begin(); it != m_animationPlayback.end();) {
        const auto nodeIt = m_entityToNode.find(it->first);
        auto* animated = nodeIt == m_entityToNode.end() ? nullptr : dynamic_cast<irr::scene::IAnimatedMeshSceneNode*>(nodeIt->second);
        if (animated == nullptr) { it = m_animationPlayback.erase(it); continue; }
        auto& state = it->second;
        const int frame = static_cast<int>(animated->getFrameNr());
        const bool wrapped = state.loop && state.previousFrame >= 0 && frame < state.previousFrame;
        if (wrapped) {
            state.nextNotify = 0;
            if (m_animationNotifyCallback) m_animationNotifyCallback(it->first, "AnimationLooped", state.clip);
        }
        while (state.nextNotify < state.notifies.size()) {
            const auto& notify = state.notifies[state.nextNotify];
            const bool crossed = wrapped ? (notify.frame > state.previousFrame || notify.frame <= frame)
                                         : (notify.frame > state.previousFrame && notify.frame <= frame);
            if (!crossed) {
                if (notify.frame > frame) break;
                ++state.nextNotify;
                continue;
            }
            if (m_animationNotifyCallback) m_animationNotifyCallback(it->first, notify.name, notify.payload);
            ++state.nextNotify;
        }
        state.previousFrame = frame;
        if (!state.loop && frame >= state.endFrame) {
            if (m_animationNotifyCallback) m_animationNotifyCallback(it->first, "AnimationEnded", state.clip);
            it = m_animationPlayback.erase(it);
        } else ++it;
    }
}

bool IrrlichtSceneService::setParticleEmitterProfile(
    core::EntityId entityId, const runtime::ParticleEmitterConfig& config, core::Vec3 extents) {
    if (!isAttached() || !entityId.isValid() || !std::isfinite(config.particlesPerSecond) ||
        !std::isfinite(config.particleLifetimeSec) || !std::isfinite(config.speedMin) ||
        !std::isfinite(config.speedMax) || config.particlesPerSecond < 0.0f ||
        config.particleLifetimeSec <= 0.0f || config.speedMin < 0.0f ||
        config.speedMax < config.speedMin || config.maxParticles == 0) return false;
    const auto found = m_entityToNode.find(entityId);
    if (found == m_entityToNode.end() || found->second == nullptr) return false;
    auto* particleNode = dynamic_cast<irr::scene::IParticleSystemSceneNode*>(found->second);
    if (particleNode == nullptr) return false;

    auto saneExtent = [](float v) { return std::isfinite(v) ? std::clamp(std::abs(v), 0.05f, 1000.0f) : 1.0f; };
    extents = {saneExtent(extents.x), saneExtent(extents.y), saneExtent(extents.z)};
    const float capacityRate = float(config.maxParticles) / config.particleLifetimeSec;
    const float rate = std::clamp(config.particlesPerSecond, 0.0f, std::min(100000.0f, capacityRate));
    const auto minRate = static_cast<irr::u32>(std::floor(rate));
    const auto maxRate = static_cast<irr::u32>(std::ceil(rate));
    const auto minLife = static_cast<irr::u32>(std::clamp(config.particleLifetimeSec * 1000.0f * 0.9f, 1.0f, 600000.0f));
    const auto maxLife = static_cast<irr::u32>(std::clamp(config.particleLifetimeSec * 1000.0f * 1.1f, float(minLife), 600000.0f));
    const float speed = (config.speedMin + config.speedMax) * 0.5f;
    const auto spreadDegrees = static_cast<irr::s32>(std::clamp(config.spreadRadians * 57.2957795f, 0.0f, 180.0f));
    const irr::core::aabbox3d<irr::f32> bounds(-extents.x, -extents.y, -extents.z, extents.x, extents.y, extents.z);
    auto* emitter = particleNode->createBoxEmitter(
        bounds, irr::core::vector3df(0.0f, speed, 0.0f), minRate, maxRate,
        irr::video::SColor(0, 255, 165, 65), irr::video::SColor(0, 255, 225, 120),
        minLife, maxLife, spreadDegrees,
        irr::core::dimension2df(0.08f, 0.08f), irr::core::dimension2df(0.42f, 0.42f));
    if (emitter == nullptr) return false;
    particleNode->setEmitter(emitter);
    emitter->drop();
    return true;
}

bool IrrlichtSceneService::setEntityMaterial(core::EntityId entityId, const MaterialParams& mat) {
    auto it = m_entities.find(entityId);
    if (it == m_entities.end()) return false;
    it->second.material = mat;
    if (auto nodeIt = m_entityToNode.find(entityId); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        applyMaterialToNode(nodeIt->second, mat);
    }
    return true;
}

std::optional<core::Vec3> IrrlichtSceneService::getEntityPosition(core::EntityId id) const {
    auto it = m_entities.find(id);
    if (it == m_entities.end()) return std::nullopt;
    return it->second.transform.position;
}

bool IrrlichtSceneService::setEntityPosition(core::EntityId id, const core::Vec3& pos) {
    auto it = m_entities.find(id);
    if (it == m_entities.end()) return false;
    it->second.transform.position = pos;
    if (auto nodeIt = m_entityToNode.find(id); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        applyTransformToNode(nodeIt->second, it->second.transform);
    }
    return true;
}

std::optional<core::Vec3> IrrlichtSceneService::getEntityScale(core::EntityId id) const {
    const auto it = m_entities.find(id);
    if (it == m_entities.end()) return std::nullopt;
    return it->second.transform.scale;
}

bool IrrlichtSceneService::setEntityScale(core::EntityId id, const core::Vec3& scale) {
    auto it = m_entities.find(id);
    if (it == m_entities.end()) return false;
    it->second.transform.scale = scale;
    if (auto nodeIt = m_entityToNode.find(id); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        applyTransformToNode(nodeIt->second, it->second.transform);
    }
    return true;
}

std::optional<core::Vec3> IrrlichtSceneService::getEntityRotation(core::EntityId id) const {
    auto it = m_entities.find(id);
    if (it == m_entities.end()) return std::nullopt;
    return it->second.transform.rotationEulerDeg;
}

bool IrrlichtSceneService::setEntityRotation(core::EntityId id, const core::Vec3& rotDeg) {
    auto it = m_entities.find(id);
    if (it == m_entities.end()) return false;
    it->second.transform.rotationEulerDeg = rotDeg;
    if (auto nodeIt = m_entityToNode.find(id); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        applyTransformToNode(nodeIt->second, it->second.transform);
    }
    return true;
}

std::optional<bool> IrrlichtSceneService::isEntityVisible(core::EntityId id) const {
    auto it = m_entities.find(id);
    if (it == m_entities.end()) return std::nullopt;
    return it->second.visible;
}

bool IrrlichtSceneService::applyPhysicsImpulse(core::EntityId id, const core::Vec3& impulse) {
    if (m_physicsBridge.hasCapturedPlayState() && m_physicsBridge.world3D().hasBody(id)) {
        return m_physicsBridge.world3D().addImpulse(id, impulse);
    }
    return m_physics.applyImpulse(id, impulse, m_components);
}

bool IrrlichtSceneService::addPhysicsForce3D(core::EntityId id, const core::Vec3& force) {
    return m_physicsBridge.world3D().addForce(id, force);
}

bool IrrlichtSceneService::setPhysicsLinearVelocity3D(core::EntityId id, const core::Vec3& velocity) {
    if (auto* rb = m_components.findComponent<core::RigidBodyComponent>(id)) {
        rb->velocity = velocity;
    }
    if (m_physicsBridge.world3D().hasBody(id)) {
        return m_physicsBridge.world3D().setLinearVelocity(id, velocity);
    }
    return m_components.findComponent<core::RigidBodyComponent>(id) != nullptr;
}

core::ISceneBridge::RaycastResult3D IrrlichtSceneService::raycastPhysics3D(
    const core::Vec3& origin,
    const core::Vec3& dir,
    float maxDistance
) {
    const physics::RaycastHit3D hit = m_physicsBridge.world3D().raycast(origin, dir, maxDistance);
    RaycastResult3D res;
    res.hit = hit.hit;
    res.entityId = hit.entityId;
    res.distance = hit.distance;
    res.point = hit.point;
    res.normal = hit.normal;
    return res;
}

bool IrrlichtSceneService::applyPhysicsImpulse2D(core::Node2DId id, const core::Vec2& impulsePx) {
    return m_physicsBridge.world2D().applyLinearImpulse(id, impulsePx);
}

bool IrrlichtSceneService::setPhysicsVelocity2D(core::Node2DId id, const core::Vec2& velocityPxPerSec) {
    if (auto* node = m_scene2D.findNode2DMutable(id)) {
        node->velocityPx = velocityPxPerSec;
    }
    if (m_physicsBridge.world2D().hasBody(id)) {
        return m_physicsBridge.world2D().setVelocity(id, velocityPxPerSec);
    }
    return m_scene2D.findNode2DMutable(id) != nullptr;
}

std::optional<core::Vec3> IrrlichtSceneService::getPhysicsVelocity3D(core::EntityId id) const {
    if (auto st = m_physicsBridge.world3D().getBodyState(id)) {
        return st->linearVelocity;
    }
    if (const auto* rb = m_components.findComponent<core::RigidBodyComponent>(id)) {
        return rb->velocity;
    }
    return std::nullopt;
}

std::optional<core::Vec2> IrrlichtSceneService::getPhysicsVelocity2D(core::Node2DId id) const {
    if (auto st = m_physicsBridge.world2D().getBodyState(id)) {
        return st->linearVelocityPx;
    }
    if (auto rec = m_scene2D.getNode2D(id)) {
        return rec->velocityPx;
    }
    return std::nullopt;
}

bool IrrlichtSceneService::isPhysicsGrounded3D(core::EntityId id) const {
    if (auto st = m_physicsBridge.world3D().getBodyState(id)) {
        return st->grounded;
    }
    if (const auto* rb = m_components.findComponent<core::RigidBodyComponent>(id)) {
        return rb->grounded;
    }
    return false;
}

bool IrrlichtSceneService::isPhysicsGrounded2D(core::Node2DId id) const {
    if (auto st = m_physicsBridge.world2D().getBodyState(id)) {
        return st->grounded;
    }
    if (auto rec = m_scene2D.getNode2D(id)) {
        return rec->onFloor;
    }
    return false;
}

bool IrrlichtSceneService::playAudioTrigger(const std::string& triggerName, core::EntityId sourceEntity) {
    core::Vec3 srcPos{};
    float maxDist = 35.0f;
    bool occluded = false;
    if (sourceEntity.isValid()) {
        if (auto p = getEntityPosition(sourceEntity)) srcPos = *p;
        if (auto* as = m_components.findComponent<core::AudioSourceComponent>(sourceEntity)) {
            maxDist = as->maxDistance;
            occluded = as->occlusionEnabled;
        }
    }
    core::Vec3 listenerPos{};
    if (m_smgr != nullptr && m_smgr->getActiveCamera() != nullptr) {
        const auto cp = m_smgr->getActiveCamera()->getAbsolutePosition();
        listenerPos = {cp.X, cp.Y, cp.Z};
    }
    return m_audio.playTrigger(triggerName, srcPos, listenerPos, maxDist, occluded);
}

bool IrrlichtSceneService::stopAudioTrigger(const std::string& triggerName) {
    return m_audio.stopTrigger(triggerName);
}

void IrrlichtSceneService::setEnvironmentTimeOfDay(float hours0To24) {
    m_environment.timeOfDay = std::fmod(std::max(0.0f, hours0To24), 24.0f);
    applyEnvironment(m_environment);
}

void IrrlichtSceneService::showHudMessage(const std::string& text, float durationSec) {
    m_hudMessage = text;
    m_hudMessageRemainingSec = std::max(0.2f, durationSec);
}

bool IrrlichtSceneService::setAITarget(core::EntityId id, const core::Vec3& target) {
    return m_ai.setTarget(id, target, m_components);
}

bool IrrlichtSceneService::setEntityBehaviorTree(core::EntityId id, authoring::behavior::Tree tree,
                                                 authoring::behavior::Blackboard blackboard) {
    if (!id.isValid() || !m_entities.contains(id) || !tree.validate().empty()) return false;
    auto* component = m_components.findComponent<core::AIBehaviorComponent>(id);
    if (component == nullptr) component = m_components.addComponent<core::AIBehaviorComponent>(id);
    if (component == nullptr) return false;
    component->behaviorTreeName = "AuthoringBehaviorTree";
    component->enabled = true;
    component->behaviorTreeJson = tree.toJson();
    component->behaviorBlackboardJson = serializeBehaviorBlackboard(blackboard);
    return m_ai.setBehaviorTree(id, std::move(tree), std::move(blackboard));
}


std::optional<core::Vec2> IrrlichtSceneService::getNode2DPosition(core::Node2DId id) const {
    if (auto rec = m_scene2D.getNode2D(id)) {
        return rec->transform.positionPx;
    }
    return std::nullopt;
}

bool IrrlichtSceneService::setNode2DPosition(core::Node2DId id, const core::Vec2& posPx) {
    return m_scene2D.setNode2DPosition(id, posPx);
}

bool IrrlichtSceneService::setNode2DVisible(core::Node2DId id, bool visible) {
    return m_scene2D.setNode2DVisible(id, visible);
}

bool IrrlichtSceneService::moveAndSlide2D(core::Node2DId id, const core::Vec2& velocityPxPerSec, float deltaSec) {
    return m_scene2D.moveAndSlide2D(id, velocityPxPerSec, deltaSec);
}

bool IrrlichtSceneService::playSpriteAnim2D(core::Node2DId id, const std::string& clipName) {
    return m_scene2D.playSpriteAnim(id, clipName);
}

bool IrrlichtSceneService::stopSpriteAnim2D(core::Node2DId id) {
    return m_scene2D.stopSpriteAnim(id);
}

bool IrrlichtSceneService::setTile2D(core::Node2DId tileMapId, int cellX, int cellY, int tileId) {
    (void)tileMapId;
    m_scene2D.tileMap().setTile(cellX, cellY, tileId, true);
    return m_scene2D.tileMap().isCellInBounds(cellX, cellY);
}

bool IrrlichtSceneService::playAudioRandomizer(const std::string& triggerCsv, float pitchMin, float pitchMax) {
    AudioRandomizerSpec spec;
    spec.triggerPool.clear();
    std::size_t start = 0;
    while (start < triggerCsv.size()) {
        const std::size_t comma = triggerCsv.find(',', start);
        const std::string token = (comma == std::string::npos)
            ? triggerCsv.substr(start)
            : triggerCsv.substr(start, comma - start);
        if (!token.empty()) {
            spec.triggerPool.push_back(token);
        }
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    if (spec.triggerPool.empty()) {
        spec.triggerPool.push_back("Play_Step_01");
    }
    spec.pitchMin = pitchMin;
    spec.pitchMax = pitchMax;
    const auto picked = m_scene2D.pickRandomizedAudio(spec);
    core::Logger::instance().info("[AudioRandomizer] Trigger=" + picked.first + " pitch=" + std::to_string(picked.second));
    return playAudioTrigger(picked.first, {});
}

bool IrrlichtSceneService::setAnimatorFloat(const std::string& controllerName, const std::string& param, float value) {
    auto* ac = core::UnityWorkflowManager::instance().findAnimator(controllerName);
    if (ac == nullptr) return false;
    ac->setFloat(param, value);
    return true;
}

bool IrrlichtSceneService::triggerAnimatorEvent(const std::string& controllerName, const std::string& triggerName) {
    auto* ac = core::UnityWorkflowManager::instance().findAnimator(controllerName);
    if (ac == nullptr) return false;
    ac->setTrigger(triggerName);
    return true;
}

bool IrrlichtSceneService::switchVirtualCamera2D(core::Node2DId camId, float blendSec) {
    m_scene2D.setActiveCamera2D(camId, blendSec);
    return true;
}

bool IrrlichtSceneService::setShader2DUniform(core::Node2DId id, const std::string& uniformName, float value) {
    auto* node = m_scene2D.findNode2DMutable(id);
    if (node == nullptr) return false;
    if (uniformName == "tint" || uniformName == "intensity" || uniformName == "flash") {
        node->shaderTintIntensity = std::clamp(value, 0.0f, 1.0f);
    } else {
        node->shader2DName = uniformName;
        node->shaderTintIntensity = std::clamp(value, 0.0f, 1.0f);
    }
    return true;
}

std::optional<SceneEntityRecord> IrrlichtSceneService::getEntity(core::EntityId entityId) const {
    auto it = m_entities.find(entityId);
    if (it == m_entities.end()) return std::nullopt;
    return it->second;
}

std::vector<SceneEntityRecord> IrrlichtSceneService::entities() const {
    std::vector<SceneEntityRecord> result;
    result.reserve(m_entityOrder.size());
    for (const core::EntityId id : m_entityOrder) {
        if (auto it = m_entities.find(id); it != m_entities.end()) {
            result.push_back(it->second);
        }
    }
    return result;
}

std::vector<SceneEntityRecord> IrrlichtSceneService::entitiesInLayer(core::LayerId layerId) const {
    std::vector<SceneEntityRecord> result;
    for (const core::EntityId id : m_entityOrder) {
        if (auto it = m_entities.find(id); it != m_entities.end() && it->second.layerId == layerId) {
            result.push_back(it->second);
        }
    }
    return result;
}

void IrrlichtSceneService::applyEnvironment(const EnvironmentSettings& settings) {
    m_environment = settings;
    if (!std::isfinite(m_environment.timeOfDay)) m_environment.timeOfDay = 13.5f;
    m_environment.timeOfDay = std::fmod(m_environment.timeOfDay, 24.0f);
    if (m_environment.timeOfDay < 0.0f) m_environment.timeOfDay += 24.0f;
    if (!std::isfinite(m_environment.fogStart)) m_environment.fogStart = 35.0f;
    if (!std::isfinite(m_environment.fogEnd)) m_environment.fogEnd = 140.0f;
    if (!std::isfinite(m_environment.fogDensity)) m_environment.fogDensity = 0.01f;
    m_environment.fogStart = std::clamp(m_environment.fogStart, 0.0f, 100000.0f);
    m_environment.fogEnd = std::clamp(m_environment.fogEnd, m_environment.fogStart + 0.01f, 100000.0f);
    m_environment.fogDensity = std::clamp(m_environment.fogDensity, 0.0f, 1.0f);
    m_environment.fogR = std::clamp(m_environment.fogR, 0, 255);
    m_environment.fogG = std::clamp(m_environment.fogG, 0, 255);
    m_environment.fogB = std::clamp(m_environment.fogB, 0, 255);
    if (!std::isfinite(m_environment.wind.x)) m_environment.wind.x = 0.0f;
    if (!std::isfinite(m_environment.wind.y)) m_environment.wind.y = 0.0f;
    if (!std::isfinite(m_environment.wind.z)) m_environment.wind.z = 0.0f;
    core::CVarSystem::instance().setFloat("e_timeOfDay", m_environment.timeOfDay);
    core::CVarSystem::instance().setFloat("e_fogDistance", m_environment.fogEnd);
    core::CVarSystem::instance().setFloat("e_fogDensity", m_environment.fogDensity);

    if (!isAttached()) return;

    // Derive natural daylight curve from timeOfDay (0..24)
    const float angle = (m_environment.timeOfDay / 24.0f) * 6.2831853f - 1.5707963f;
    const float sunElev = std::clamp(std::sin(angle) * 0.5f + 0.5f, 0.08f, 1.0f);
    const float ambientScale = 0.14f + 0.28f * sunElev;
    m_smgr->setAmbientLight(irr::video::SColorf(
        ambientScale * 0.92f,
        ambientScale * 0.96f,
        ambientScale * 1.06f,
        1.0f
    ));

    m_driver->setFog(
        irr::video::SColor(255, m_environment.fogR, m_environment.fogG, m_environment.fogB),
        irr::video::EFT_FOG_LINEAR,
        m_environment.fogStart,
        m_environment.fogEnd,
        m_environment.fogDensity,
        true,
        false
    );

    for (const auto& [id, node] : m_entityToNode) {
        auto entIt = m_entities.find(id);
        if (node != nullptr && entIt != m_entities.end()) {
            applyMaterialToNode(node, entIt->second.material);
        }
    }
}

std::tuple<int, int, int> IrrlichtSceneService::skyClearColorRgb() const {
    const float angle = (m_environment.timeOfDay / 24.0f) * 6.2831853f - 1.5707963f;
    const float dayFactor = std::clamp(std::sin(angle) * 0.5f + 0.5f, 0.0f, 1.0f);
    const int r = static_cast<int>(16 + dayFactor * 26);
    const int g = static_cast<int>(20 + dayFactor * 34);
    const int b = static_cast<int>(28 + dayFactor * 46);
    return {r, g, b};
}

void IrrlichtSceneService::tickHudTimer(float deltaSec) {
    if (m_hudMessageRemainingSec > 0.0f) {
        m_hudMessageRemainingSec -= deltaSec;
        if (m_hudMessageRemainingSec <= 0.0f) {
            m_hudMessageRemainingSec = 0.0f;
            m_hudMessage.clear();
        }
    }
}

std::string IrrlichtSceneService::activeHudMessage() const {
    return (m_hudMessageRemainingSec > 0.0f) ? m_hudMessage : std::string{};
}

void IrrlichtSceneService::resetSimulation() {
    const bool fastNoSceneReload = core::CVarSystem::instance().getBool("ed_fastPlayNoSceneReload", false);
    if (!fastNoSceneReload) {
        m_physics.reset();
        m_ai.reset();
        m_audio.stopAll();
        rebuildAINavMesh();
    }
    m_physicsBridge.rebuildAndCaptureInitialState(*this, m_components, m_scene2D, &m_terrain);
    m_scene2D.trigger2DStartScripts();
}

void IrrlichtSceneService::stopSimulation() {
    m_audio.stopAll();
    m_physicsBridge.stopAndRestoreInitialState(*this, m_components, m_scene2D);
}

void IrrlichtSceneService::rebuildAINavMesh() {
    std::vector<AABB2D> obstacles;
    for (const auto& [id, rec] : m_entities) {
        if (rec.kind == EntityKind::PointLight || rec.kind == EntityKind::Empty ||
            rec.kind == EntityKind::Decal || rec.kind == EntityKind::ParticleEmitter) {
            continue;
        }
        if (m_components.findComponent<core::AIBehaviorComponent>(id) != nullptr ||
            m_components.findComponent<core::TriggerVolumeComponent>(id) != nullptr) {
            continue;
        }
        if (auto* rb = m_components.findComponent<core::RigidBodyComponent>(id); rb && !rb->isStatic) {
            continue;
        }
        const float hx = std::max(0.5f, rec.transform.scale.x);
        const float hz = std::max(0.5f, rec.transform.scale.z);
        obstacles.push_back({
            rec.transform.position.x - hx,
            rec.transform.position.z - hz,
            rec.transform.position.x + hx,
            rec.transform.position.z + hz
        });
    }
    m_ai.rebuildNavMesh(obstacles);
}

void IrrlichtSceneService::stepSimulation(float deltaSec) {
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    // Rev. 10 CSSP: register/update scene entities in the bound open-world scheduler
    // before simulation so due gameplay ticks observe the pre-step state and contact
    // promotion can be requested by physics/gameplay during the step.
    if (m_csspSync != nullptr) {
        m_csspStates.clear();
        m_csspStates.reserve(m_entities.size());
        for (const core::EntityId id : m_entityOrder) {
            const auto it = m_entities.find(id);
            if (it == m_entities.end()) continue;
            const auto& record = it->second;
            streaming::cssp::GameplayEntityState state;
            state.id = record.id.value;
            // streaming::cssp::Vec3 and core::Vec3 are distinct aggregates; convert
            // component-wise (no implicit conversion exists between the types).
            state.position = {record.transform.position.x, record.transform.position.y,
                              record.transform.position.z};
            state.traits.player = (record.id == m_csspPlayer);
            state.traits.visible = record.visible;
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
            if (const auto hint = m_csspStrideHints.find(id); hint != m_csspStrideHints.end())
                state.traits.strideHint = hint->second;
#endif
            for (const auto& component : m_components.componentsForEntity(id)) {
                if (!component || !component->enabled) continue;
                switch (component->kind()) {
                    case core::ComponentKind::TriggerVolume:
                        // Contact participants stay at stride 1 for responsive triggers.
                        state.traits.criticalPhysics = true;
                        break;
                    case core::ComponentKind::RigidBody:
                        // Kinematic (1) and dynamic (2) bodies move under gameplay/physics.
                        state.traits.moving = state.traits.moving ||
                            std::static_pointer_cast<core::RigidBodyComponent>(component)->motionType != 0;
                        break;
                    case core::ComponentKind::AIBehavior:
                        state.traits.moving = true;
                        break;
                    default:
                        break;
                }
            }
            m_csspStates.push_back(state);
        }
        const streaming::Vec3 csspCamera{m_csspCamera.x, m_csspCamera.y, m_csspCamera.z};
        const auto syncResult = m_csspSync->frameSync(m_csspStates, csspCamera, m_csspFrame++);
        if (m_csspTickHandler && !syncResult.due.empty()) {
            m_csspTickHandler(std::span<const std::uint64_t>{syncResult.due.data(), syncResult.due.size()});
        }
    }
#endif
    m_physicsBridge.step(deltaSec, *this, m_components, m_scene2D, &m_terrain);
    m_physics.stepSimulation(deltaSec, *this, m_components, &m_terrain, m_environment.wind, false);
    m_ai.stepAI(deltaSec, *this, m_components);
    m_trackView.tick(deltaSec, *this);
    m_scene2D.step2DSimulation(deltaSec, false);
    core::UnityWorkflowManager::instance().coroutines().step(deltaSec);
    for (auto& ac : core::UnityWorkflowManager::instance().animators()) {
        ac.evaluate(deltaSec);
    }
}

#if IRRCRY_ENABLE_CSSP_SCHEDULER
void IrrlichtSceneService::setCsspScheduler(
    streaming::cssp::ChronoStrideScheduler* scheduler,
    std::function<void(std::span<const std::uint64_t>)> tickHandler) {
    m_csspScheduler = scheduler;
    m_csspTickHandler = std::move(tickHandler);
    m_csspSync = scheduler != nullptr
        ? std::make_unique<streaming::cssp::CsspEntitySync>(*scheduler)
        : nullptr;
    if (m_csspSync == nullptr) m_csspStates.clear();
}

void IrrlichtSceneService::setCsspCameraPosition(core::Vec3 camera) noexcept {
    m_csspCamera = camera;
}

void IrrlichtSceneService::setCsspPlayerEntity(core::EntityId id) noexcept {
    m_csspPlayer = id;
}

bool IrrlichtSceneService::promoteCsspEntity(core::EntityId id, const std::string& reason) {
    if (m_csspSync == nullptr || !id.isValid()) return false;
    return m_csspSync->promoteForContact(id.value, m_csspFrame, reason);
}

std::size_t IrrlichtSceneService::csspTrackedCount() const noexcept {
    return m_csspSync != nullptr ? m_csspSync->trackedCount() : 0;
}
#endif

void IrrlichtSceneService::renderPhysicsDebugOverlay() const {
    m_physicsBridge.renderDebugOverlay3D(m_driver);
}

void IrrlichtSceneService::assignGroup(const std::string& groupName, const std::vector<core::EntityId>& memberIds) {
    for (core::EntityId id : memberIds) {
        setEntityGroup(id, groupName);
    }
}

bool IrrlichtSceneService::savePrefabToFile(
    const std::vector<core::EntityId>& memberIds,
    const std::string& filePath,
    std::string* outError,
    bool detachExternalParents
) const {
    if (memberIds.empty()) {
        if (outError) *outError = "No entities selected for prefab export.";
        return false;
    }

    std::ofstream file(core::pathFromUtf8(filePath), std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open prefab file for writing: " + filePath;
        return false;
    }

    std::unordered_set<std::uint64_t> includedIds;
    includedIds.reserve(memberIds.size());
    for (const core::EntityId id : memberIds) if (id.isValid()) includedIds.insert(id.value);

    std::ostringstream oss;
    oss << std::setprecision(5);
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    oss << "<CryPrefab version=\"1\">\n";
    oss << "  <Entities>\n";
    std::unordered_set<std::uint64_t> writtenIds;
    for (core::EntityId id : memberIds) {
        if (!id.isValid() || !writtenIds.insert(id.value).second) continue;
        if (auto rec = getEntity(id)) {
            if (detachExternalParents && rec->parentId.isValid() &&
                !includedIds.contains(rec->parentId.value)) {
                // A copied child selected without its original parent becomes a
                // detached prefab root. Internal parent links remain unchanged.
                rec->parentId = {};
            }
            writeEntityXml(oss, *rec, m_components, 4);
        }
    }
    oss << "  </Entities>\n";
    oss << "</CryPrefab>\n";

    const std::string xml = oss.str();
    file.write(xml.data(), static_cast<std::streamsize>(xml.size()));
    return file.good();
}

std::vector<core::EntityId> IrrlichtSceneService::instantiatePrefabFromFile(
    const std::string& filePath,
    const core::Vec3& offset,
    std::string* outError
) {
    std::vector<core::EntityId> spawned;
    std::ifstream file(core::pathFromUtf8(filePath), std::ios::binary);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open prefab file: " + filePath;
        return spawned;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();

    XmlElement root;
    std::string xmlText = buffer.str();
    MiniXmlParser parser(std::move(xmlText));
    std::string parseError;
    if (!parser.parseRoot(root, &parseError)) {
        if (outError) *outError = "Failed to parse prefab '" + filePath + "': " + parseError;
        return spawned;
    }
    if (root.tag != "CryPrefab") {
        if (outError) {
            *outError = "Invalid root element <" + root.tag + "> in prefab '" + filePath +
                        "'; expected <CryPrefab>.";
        }
        return spawned;
    }

    std::unordered_map<std::uint64_t, core::EntityId> legacyToNew;
    std::vector<std::pair<core::EntityId, std::uint64_t>> pendingParents;
    auto rollback = [&]() noexcept {
        for (auto it = spawned.rbegin(); it != spawned.rend(); ++it) (void)destroyEntity(*it);
        spawned.clear();
    };
    for (const auto& child : root.children) {
        if (child.tag != "Entities") continue;
        for (const auto& ee : child.children) {
            if (ee.tag != "Entity") continue;
            const EntityKind kind = parseEntityKind(ee.attrs.contains("kind") ? ee.attrs.at("kind") : "Empty");
            const std::string name = (ee.attrs.contains("name") ? ee.attrs.at("name") : "PrefabItem") + "_Inst";
            const std::string group = ee.attrs.contains("group") ? ee.attrs.at("group") : "PrefabGroup";
            const std::string asset = ee.attrs.contains("assetPath") ? ee.attrs.at("assetPath") : "";
            const bool vis = ee.attrs.contains("visible") ? parseBool(ee.attrs.at("visible"), true) : true;
            const std::uint64_t oldParent = ee.attrs.contains("parentId") ? parseU64(ee.attrs.at("parentId")) : 0;

            core::Transform tf;
            // Prefab offsets are applied to hierarchy roots only. Offsetting
            // every local child transform would distort the copied hierarchy.
            const core::Vec3 rootOffset = oldParent == 0 ? offset : core::Vec3{};
            tf.position.x = parseFloat(ee.attrs.contains("px") ? ee.attrs.at("px") : "0") + rootOffset.x;
            tf.position.y = parseFloat(ee.attrs.contains("py") ? ee.attrs.at("py") : "0") + rootOffset.y;
            tf.position.z = parseFloat(ee.attrs.contains("pz") ? ee.attrs.at("pz") : "0") + rootOffset.z;
            tf.rotationEulerDeg.x = parseFloat(ee.attrs.contains("rx") ? ee.attrs.at("rx") : "0");
            tf.rotationEulerDeg.y = parseFloat(ee.attrs.contains("ry") ? ee.attrs.at("ry") : "0");
            tf.rotationEulerDeg.z = parseFloat(ee.attrs.contains("rz") ? ee.attrs.at("rz") : "0");
            tf.scale.x = parseFloat(ee.attrs.contains("sx") ? ee.attrs.at("sx") : "1", 1.0f);
            tf.scale.y = parseFloat(ee.attrs.contains("sy") ? ee.attrs.at("sy") : "1", 1.0f);
            tf.scale.z = parseFloat(ee.attrs.contains("sz") ? ee.attrs.at("sz") : "1", 1.0f);

            const core::EntityId newId = createEntity(kind, name, m_defaultLayerId, tf, vis, {}, asset, group);
            if (!newId.isValid()) {
                rollback();
                if (outError) *outError = "Scene rejected an entity while instantiating prefab '" + filePath + "'; the entire drop was rolled back.";
                return {};
            }
            spawned.push_back(newId);
            const std::uint64_t oldId = ee.attrs.contains("id") ? parseU64(ee.attrs.at("id")) : 0;
            if (oldId != 0 && !legacyToNew.emplace(oldId, newId).second) {
                rollback();
                if (outError) *outError = "Prefab contains duplicate legacy entity id " + std::to_string(oldId) + "; the entire drop was rolled back.";
                return {};
            }
            if (oldParent != 0) pendingParents.emplace_back(newId, oldParent);

            for (const auto& sub : ee.children) {
                if (sub.tag == "Material") {
                    setEntityMaterial(newId, parseMaterialElement(sub, kind));
                } else if (sub.tag == "Components") {
                    parseEntityComponents(sub, newId, m_components);
                }
            }
        }
    }
    for (const auto& [childId, oldParent] : pendingParents) {
        const auto parent = legacyToNew.find(oldParent);
        if (parent == legacyToNew.end() || !setEntityParent(childId, parent->second)) {
            rollback();
            if (outError) *outError = "Prefab has an unresolved or invalid parent reference " + std::to_string(oldParent) + "; the entire drop was rolled back.";
            return {};
        }
    }
    if (outError) outError->clear();
    return spawned;
}

bool IrrlichtSceneService::saveLevelToFile(const std::string& filePath, std::string* outError) const {
    const std::filesystem::path destination = core::pathFromUtf8(filePath);
    std::string extension = destination.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (extension == ".elbin") {
        if (outError) *outError = ".elbin is a cooked, read-only level format. Save the editable source as .elevel and use the level cooker to produce .elbin.";
        return false;
    }
    if (!extension.empty() && extension != ".elevel" && extension != ".crylevel" && extension != ".xml") {
        if (outError) *outError = "Unsupported level output extension. Use .elevel (recommended) or .crylevel/.xml for legacy export.";
        return false;
    }
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    if (extension.empty() || extension == ".elevel") {
        level::LevelDocument document;
        document.name = core::pathToUtf8(destination.stem());
        if (document.name.empty()) document.name = "Untitled";
        document.mode = level::LevelMode::Hybrid;
        if (m_levelGuid.isZero()) {
            std::array<std::uint8_t, 16> bytes{};
            std::random_device random;
            for (auto& byte : bytes) byte = static_cast<std::uint8_t>(random());
            bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0f) | 0x40);
            bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3f) | 0x80);
            m_levelGuid = assetfmt::Guid::fromBytes(bytes);
        }
        document.levelGuid = m_levelGuid;

        document.environment.timeOfDay = m_environment.timeOfDay;
        document.environment.fogStart = m_environment.fogStart;
        document.environment.fogEnd = m_environment.fogEnd;
        document.environment.fogDensity = m_environment.fogDensity;
        document.environment.fogEnabled = m_environment.fogEnabled;
        document.environment.fogR = m_environment.fogR;
        document.environment.fogG = m_environment.fogG;
        document.environment.fogB = m_environment.fogB;
        document.environment.wind = m_environment.wind;
        document.terrain.visible = m_terrain.isVisible();
        document.terrain.heightData = m_terrain.serializeHeights();
        document.terrain.paintData = m_terrain.serializePaintLayers();
        document.events = m_levelEvents;

        for (const auto& layer : layers()) {
            document.layers.push_back({layer.id.value, layer.name, layer.visible, layer.frozen});
        }

        auto addInt = [](level::LevelComponent& c, const char* name, std::int64_t value) {
            level::ComponentParamValue p; p.kind=level::ComponentParamValue::Kind::Int; p.intValue=value; c.params.emplace_back(name,std::move(p));
        };
        auto addFloat = [](level::LevelComponent& c, const char* name, float value) {
            level::ComponentParamValue p; p.kind=level::ComponentParamValue::Kind::Float; p.floatValue=value; c.params.emplace_back(name,std::move(p));
        };
        auto addBool = [](level::LevelComponent& c, const char* name, bool value) {
            level::ComponentParamValue p; p.kind=level::ComponentParamValue::Kind::Bool; p.boolValue=value; c.params.emplace_back(name,std::move(p));
        };
        auto addVec3 = [](level::LevelComponent& c, const char* name, const core::Vec3& value) {
            level::ComponentParamValue p; p.kind=level::ComponentParamValue::Kind::Vec3; p.vec3Value=value; c.params.emplace_back(name,std::move(p));
        };
        auto addString = [](level::LevelComponent& c, const char* name, const std::string& value) {
            level::ComponentParamValue p; p.kind=level::ComponentParamValue::Kind::String; p.textValue=value; c.params.emplace_back(name,std::move(p));
        };

        for (const auto& record : entities()) {
            level::LevelEntity entity;
            entity.id = record.id.value;
            entity.name = record.name;
            entity.kind = static_cast<std::uint32_t>(record.kind);
            entity.layerId = record.layerId.value;
            entity.transform = record.transform;
            entity.visible = record.visible;
            entity.parentId = record.parentId.value;
            entity.assetPath = record.assetPath;
            {
                level::LevelMaterial material;
                for (int i=0;i<4;++i) material.textureLayers[i]=record.material.textureLayer(i);
                material.diffuseR=record.material.diffuseR; material.diffuseG=record.material.diffuseG;
                material.diffuseB=record.material.diffuseB; material.diffuseA=record.material.diffuseA;
                material.ambientR=record.material.ambientR; material.ambientG=record.material.ambientG; material.ambientB=record.material.ambientB;
                material.specularR=record.material.specularR; material.specularG=record.material.specularG; material.specularB=record.material.specularB;
                material.emissiveR=record.material.emissiveR; material.emissiveG=record.material.emissiveG; material.emissiveB=record.material.emissiveB;
                material.shininess=record.material.shininess; material.wireframe=record.material.wireframe;
                material.lighting=record.material.lighting; material.backfaceCulling=record.material.backfaceCulling;
                material.transparent=record.material.transparent;
                entity.material=std::move(material);
            }
            for (const auto& component : m_components.componentsForEntity(record.id)) {
                if (!component) continue;
                level::LevelComponent saved;
                saved.componentKind=static_cast<std::uint8_t>(component->kind());
                saved.enabled=component->enabled;
                if (const auto* body=dynamic_cast<const core::RigidBodyComponent*>(component.get())) {
                    addInt(saved,"motionType",body->motionType); addInt(saved,"shapeType",body->shapeType);
                    addFloat(saved,"mass",body->mass); addBool(saved,"isStatic",body->isStatic);
                    addBool(saved,"useGravity",body->useGravity); addFloat(saved,"gravityScale",body->gravityScale);
                    addFloat(saved,"friction",body->friction); addFloat(saved,"restitution",body->restitution);
                    addFloat(saved,"linearDamping",body->linearDamping); addBool(saved,"ccdEnabled",body->ccdEnabled);
                    addVec3(saved,"velocity",body->velocity); addVec3(saved,"halfExtents",body->halfExtents);
                    addFloat(saved,"radius",body->radius); addFloat(saved,"halfHeight",body->halfHeight);
                } else if (const auto* trigger=dynamic_cast<const core::TriggerVolumeComponent*>(component.get())) {
                    addVec3(saved,"halfExtents",trigger->halfExtents); addString(saved,"eventName",trigger->eventName);
                } else if (const auto* source=dynamic_cast<const core::AudioSourceComponent*>(component.get())) {
                    addString(saved,"audioTrigger",source->audioTrigger); addFloat(saved,"volume",source->volume);
                    addFloat(saved,"maxDistance",source->maxDistance); addBool(saved,"occlusionEnabled",source->occlusionEnabled);
                    addBool(saved,"loop",source->loop);
                } else if (const auto* behavior=dynamic_cast<const core::AIBehaviorComponent*>(component.get())) {
                    addString(saved,"behaviorTreeName",behavior->behaviorTreeName); addString(saved,"behaviorTreeJson",behavior->behaviorTreeJson);
                    addString(saved,"behaviorBlackboardJson",behavior->behaviorBlackboardJson); addFloat(saved,"moveSpeed",behavior->moveSpeed);
                    addFloat(saved,"sightRange",behavior->sightRange); addVec3(saved,"patrolTarget",behavior->patrolTarget);
                } else if (const auto* cloth=dynamic_cast<const core::ClothWindComponent*>(component.get())) {
                    addFloat(saved,"windSensitivity",cloth->windSensitivity); addFloat(saved,"damping",cloth->damping);
                } else if (const auto* instance=dynamic_cast<const core::PrefabInstanceComponent*>(component.get())) {
                    addString(saved,"prefabGuid",instance->prefabGuid); addString(saved,"instanceGuid",instance->instanceGuid);
                    addString(saved,"localNodeId",instance->localNodeId); addString(saved,"parentNodeId",instance->parentNodeId);
                    addInt(saved,"parentEntity",static_cast<std::int64_t>(instance->parentEntity.value));
                }
                entity.components.push_back(std::move(saved));
            }
            if (const auto script=m_scriptComponents.find(record.id); script!=m_scriptComponents.end()) entity.script=script->second;
            if (const auto stride=m_csspStrideHints.find(record.id); stride!=m_csspStrideHints.end()) entity.strideHint=stride->second;
            document.entities.push_back(std::move(entity));
        }

        const auto& tileMap=m_scene2D.tileMap();
        level::LevelTileMap tilemap;
        tilemap.name="Main";
        tilemap.cellSizePx=static_cast<std::uint32_t>(tileMap.tileSizePx());
        tilemap.width=static_cast<std::uint32_t>(tileMap.cols());
        tilemap.height=static_cast<std::uint32_t>(tileMap.rows());
        tilemap.cells.reserve(static_cast<std::size_t>(tilemap.width)*tilemap.height);
        for (int y=0;y<tileMap.rows();++y) for (int x=0;x<tileMap.cols();++x) {
            const auto cell=tileMap.getTile(x,y);
            std::uint8_t flags=0;
            if (cell.physicsSolid) flags|=1u;
            if (cell.oneWayPlatform) flags|=2u;
            if (!cell.navWalkable) flags|=4u;
            tilemap.cells.push_back({cell.tileId,cell.bitmask,flags});
        }
        document.tilemaps.push_back(std::move(tilemap));

        if (!level::saveELevel(destination, document, outError)) return false;
        if (outError) outError->clear();
        return true;
    }
#else
    if (extension.empty() || extension == ".elevel") {
        if (outError) *outError = ".elevel support is disabled in this build; enable the project/level-format module or use the legacy .crylevel export explicitly.";
        return false;
    }
#endif

    if (extension != ".crylevel" && extension != ".xml") {
        if (outError) *outError = "Legacy XML export requires a .crylevel or .xml extension.";
        return false;
    }
    // Explicit legacy path for older external tools and importers.
    std::ofstream file(core::pathFromUtf8(filePath), std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open level file for writing: " + filePath;
        return false;
    }
    std::ostringstream oss;
    oss << std::setprecision(5);
    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    oss << "<CryLevel version=\"1\">\n";
    oss << "  <Environment timeOfDay=\"" << m_environment.timeOfDay
        << "\" fogStart=\"" << m_environment.fogStart
        << "\" fogEnd=\"" << m_environment.fogEnd
        << "\" fogDensity=\"" << m_environment.fogDensity
        << "\" fogEnabled=\"" << (m_environment.fogEnabled ? 1 : 0)
        << "\" fogR=\"" << m_environment.fogR
        << "\" fogG=\"" << m_environment.fogG
        << "\" fogB=\"" << m_environment.fogB
        << "\" windX=\"" << m_environment.wind.x
        << "\" windY=\"" << m_environment.wind.y
        << "\" windZ=\"" << m_environment.wind.z << "\" />\n";
    oss << "  <Terrain visible=\"" << (m_terrain.isVisible() ? 1 : 0)
        << "\" heights=\"" << m_terrain.serializeHeights() << "\" />\n";
    oss << "  <Layers>\n";
    for (const auto& layer : layers()) {
        oss << "    <Layer id=\"" << layer.id.value << "\" name=\"" << escapeXml(layer.name)
            << "\" visible=\"" << (layer.visible ? 1 : 0)
            << "\" frozen=\"" << (layer.frozen ? 1 : 0) << "\" />\n";
    }
    oss << "  </Layers>\n  <Entities>\n";
    for (const auto& rec : entities()) writeEntityXml(oss, rec, m_components, 4);
    oss << "  </Entities>\n";
    const std::string eventJson = core::json::dump(events::LevelEventSystem::toJson(m_levelEvents), 0);
    oss << "  <Events data=\"" << escapeXml(eventJson) << "\" />\n</CryLevel>\n";
    const std::string xml = oss.str();
    file.write(xml.data(), static_cast<std::streamsize>(xml.size()));
    if (!file.good()) { if (outError) *outError = "Failed to write legacy level: " + filePath; return false; }
    if (outError) outError->clear();
    return true;
}

bool IrrlichtSceneService::loadLevelFromFile(const std::string& filePath, std::string* outError) {
    if (!isAttached()) return false;
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    // Rev. 11 level formats take precedence for their extensions.
    const auto dot = filePath.rfind('.');
    if (dot != std::string::npos) {
        auto extension = filePath.substr(dot + 1);
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (extension == "elevel" || extension == "elbin") {
            return loadELevelFile(filePath, outError);
        }
    }
#endif
    std::ifstream file(core::pathFromUtf8(filePath), std::ios::binary);
    if (!file.is_open()) {
        if (outError) *outError = "Cannot open level file: " + filePath;
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();

    XmlElement root;
    std::string xmlText = buffer.str();
    MiniXmlParser parser(std::move(xmlText));
    std::string parseError;
    if (!parser.parseRoot(root, &parseError)) {
        if (outError) *outError = "Failed to parse level '" + filePath + "': " + parseError;
        return false;
    }
    if (root.tag != "CryLevel") {
        if (outError) {
            *outError = "Invalid root element <" + root.tag + "> in level '" + filePath +
                        "'; expected <CryLevel>.";
        }
        return false;
    }

    clearScene();
    std::vector<std::pair<core::EntityId, core::EntityId>> pendingParents;

    for (const auto& child : root.children) {
        if (child.tag == "Environment") {
            EnvironmentSettings env;
            if (child.attrs.contains("timeOfDay")) env.timeOfDay = parseFloat(child.attrs.at("timeOfDay"), 13.5f);
            if (child.attrs.contains("fogStart")) env.fogStart = parseFloat(child.attrs.at("fogStart"), 35.0f);
            if (child.attrs.contains("fogEnd")) env.fogEnd = parseFloat(child.attrs.at("fogEnd"), 140.0f);
            if (child.attrs.contains("fogDensity")) env.fogDensity = parseFloat(child.attrs.at("fogDensity"), 0.01f);
            if (child.attrs.contains("fogEnabled")) env.fogEnabled = parseBool(child.attrs.at("fogEnabled"), true);
            if (child.attrs.contains("fogR")) env.fogR = parseInt(child.attrs.at("fogR"), 30);
            if (child.attrs.contains("fogG")) env.fogG = parseInt(child.attrs.at("fogG"), 36);
            if (child.attrs.contains("fogB")) env.fogB = parseInt(child.attrs.at("fogB"), 46);
            if (child.attrs.contains("windX")) env.wind.x = parseFloat(child.attrs.at("windX"), 1.5f);
            if (child.attrs.contains("windY")) env.wind.y = parseFloat(child.attrs.at("windY"), 0.0f);
            if (child.attrs.contains("windZ")) env.wind.z = parseFloat(child.attrs.at("windZ"), 0.5f);
            applyEnvironment(env);
        } else if (child.tag == "Terrain") {
            const bool vis = child.attrs.contains("visible") && parseBool(child.attrs.at("visible"), false);
            if (child.attrs.contains("heights")) {
                m_terrain.deserializeHeights(child.attrs.at("heights"));
            }
            m_terrain.setVisible(vis);
        } else if (child.tag == "Events") {
            if (child.attrs.contains("data")) {
                try { core::json::Parser eventParser(child.attrs.at("data")); auto value = eventParser.parse(); std::string eventError;
                    if (!events::LevelEventSystem::fromJson(value, m_levelEvents, &eventError) && outError) *outError = eventError;
                } catch (const std::exception& e) { if (outError) *outError = std::string("Invalid level Events data: ") + e.what(); }
            }
        } else if (child.tag == "Layers") {
            for (const auto& le : child.children) {
                if (le.tag != "Layer") continue;
                const core::LayerId lid{le.attrs.contains("id") ? parseU64(le.attrs.at("id")) : 0};
                const std::string lname = le.attrs.contains("name") ? le.attrs.at("name") : "Layer";
                const core::LayerId created = createLayer(lname, lid);
                if (le.attrs.contains("visible")) setLayerVisible(created, parseBool(le.attrs.at("visible"), true));
                if (le.attrs.contains("frozen")) setLayerFrozen(created, parseBool(le.attrs.at("frozen"), false));
            }
        } else if (child.tag == "Entities") {
            for (const auto& ee : child.children) {
                if (ee.tag != "Entity") continue;
                const core::EntityId eid{ee.attrs.contains("id") ? parseU64(ee.attrs.at("id")) : 0};
                const core::LayerId lid{ee.attrs.contains("layerId") ? parseU64(ee.attrs.at("layerId")) : 0};
                const EntityKind kind = parseEntityKind(ee.attrs.contains("kind") ? ee.attrs.at("kind") : "Empty");
                const std::string name = ee.attrs.contains("name") ? ee.attrs.at("name") : "Entity";
                const std::string group = ee.attrs.contains("group") ? ee.attrs.at("group") : "";
                const std::string asset = ee.attrs.contains("assetPath") ? ee.attrs.at("assetPath") : "";
                const bool vis = ee.attrs.contains("visible") ? parseBool(ee.attrs.at("visible"), true) : true;

                core::Transform tf;
                tf.position.x = parseFloat(ee.attrs.contains("px") ? ee.attrs.at("px") : "0");
                tf.position.y = parseFloat(ee.attrs.contains("py") ? ee.attrs.at("py") : "0");
                tf.position.z = parseFloat(ee.attrs.contains("pz") ? ee.attrs.at("pz") : "0");
                tf.rotationEulerDeg.x = parseFloat(ee.attrs.contains("rx") ? ee.attrs.at("rx") : "0");
                tf.rotationEulerDeg.y = parseFloat(ee.attrs.contains("ry") ? ee.attrs.at("ry") : "0");
                tf.rotationEulerDeg.z = parseFloat(ee.attrs.contains("rz") ? ee.attrs.at("rz") : "0");
                tf.scale.x = parseFloat(ee.attrs.contains("sx") ? ee.attrs.at("sx") : "1", 1.0f);
                tf.scale.y = parseFloat(ee.attrs.contains("sy") ? ee.attrs.at("sy") : "1", 1.0f);
                tf.scale.z = parseFloat(ee.attrs.contains("sz") ? ee.attrs.at("sz") : "1", 1.0f);

                const core::EntityId created = createEntity(kind, name, lid, tf, vis, eid, asset, group);
                if (!created.isValid()) continue;
                const core::EntityId parentId{ee.attrs.contains("parentId") ? parseU64(ee.attrs.at("parentId")) : 0};
                if (parentId.isValid()) pendingParents.emplace_back(created, parentId);

                for (const auto& sub : ee.children) {
                    if (sub.tag == "Material") {
                        setEntityMaterial(created, parseMaterialElement(sub, kind));
                    } else if (sub.tag == "Components") {
                        parseEntityComponents(sub, created, m_components);
                    }
                }
            }
        }
    }

    for (const auto& [childId, parentId] : pendingParents) {
        if (!setEntityParent(childId, parentId)) {
            if (outError) *outError = "Level contains an invalid or cyclic entity parent link.";
            return false;
        }
    }
    if (!m_defaultLayerId.isValid()) {
        m_defaultLayerId = createLayer("Main");
    }
    rebuildAINavMesh();
    return true;
}

#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
namespace {
// Component param lookup helpers for .elevel loading.
const level::ComponentParamValue* findLevelParam(const level::LevelComponent& component, const char* name) {
    for (const auto& [paramName, value] : component.params)
        if (paramName == name) return &value;
    return nullptr;
}
float paramFloat(const level::LevelComponent& component, const char* name, float fallback) {
    const auto* param = findLevelParam(component, name);
    if (param == nullptr) return fallback;
    if (param->kind == level::ComponentParamValue::Kind::Float) return param->floatValue;
    if (param->kind == level::ComponentParamValue::Kind::Int) return static_cast<float>(param->intValue);
    return fallback;
}
std::int64_t paramInt(const level::LevelComponent& component, const char* name, std::int64_t fallback) {
    const auto* param = findLevelParam(component, name);
    return param != nullptr && param->kind == level::ComponentParamValue::Kind::Int ? param->intValue : fallback;
}
bool paramBool(const level::LevelComponent& component, const char* name, bool fallback) {
    const auto* param = findLevelParam(component, name);
    return param != nullptr && param->kind == level::ComponentParamValue::Kind::Bool ? param->boolValue : fallback;
}
core::Vec3 paramVec3(const level::LevelComponent& component, const char* name, core::Vec3 fallback) {
    const auto* param = findLevelParam(component, name);
    return param != nullptr && param->kind == level::ComponentParamValue::Kind::Vec3 ? param->vec3Value : fallback;
}
std::string paramString(const level::LevelComponent& component, const char* name, const std::string& fallback) {
    const auto* param = findLevelParam(component, name);
    return param != nullptr && param->kind == level::ComponentParamValue::Kind::String ? param->textValue : fallback;
}
} // namespace

void IrrlichtSceneService::applyLevelComponent(core::EntityId id, const level::LevelComponent& component) {
    switch (static_cast<core::ComponentKind>(component.componentKind)) {
        case core::ComponentKind::RigidBody: {
            auto* body = m_components.addComponent<core::RigidBodyComponent>(id);
            if (body == nullptr) return;
            body->enabled = component.enabled;
            body->motionType = static_cast<int>(paramInt(component, "motionType", body->motionType));
            body->shapeType = static_cast<int>(paramInt(component, "shapeType", body->shapeType));
            body->mass = paramFloat(component, "mass", body->mass);
            body->isStatic = paramBool(component, "isStatic", body->isStatic);
            body->useGravity = paramBool(component, "useGravity", body->useGravity);
            body->gravityScale = paramFloat(component, "gravityScale", body->gravityScale);
            body->friction = paramFloat(component, "friction", body->friction);
            body->restitution = paramFloat(component, "restitution", body->restitution);
            body->linearDamping = paramFloat(component, "linearDamping", body->linearDamping);
            body->ccdEnabled = paramBool(component, "ccdEnabled", body->ccdEnabled);
            body->velocity = paramVec3(component, "velocity", body->velocity);
            body->halfExtents = paramVec3(component, "halfExtents", body->halfExtents);
            body->radius = paramFloat(component, "radius", body->radius);
            body->halfHeight = paramFloat(component, "halfHeight", body->halfHeight);
            break;
        }
        case core::ComponentKind::TriggerVolume: {
            auto* trigger = m_components.addComponent<core::TriggerVolumeComponent>(id);
            if (trigger == nullptr) return;
            trigger->enabled = component.enabled;
            trigger->halfExtents = paramVec3(component, "halfExtents", trigger->halfExtents);
            trigger->eventName = paramString(component, "eventName", trigger->eventName);
            break;
        }
        case core::ComponentKind::AudioSource: {
            auto* source = m_components.addComponent<core::AudioSourceComponent>(id);
            if (source == nullptr) return;
            source->enabled = component.enabled;
            source->audioTrigger = paramString(component, "audioTrigger", source->audioTrigger);
            source->volume = paramFloat(component, "volume", source->volume);
            source->maxDistance = paramFloat(component, "maxDistance", source->maxDistance);
            source->loop = paramBool(component, "loop", source->loop);
            break;
        }
        case core::ComponentKind::AIBehavior: {
            auto* behavior = m_components.addComponent<core::AIBehaviorComponent>(id);
            if (behavior == nullptr) return;
            behavior->enabled = component.enabled;
            behavior->behaviorTreeName = paramString(component, "behaviorTreeName", behavior->behaviorTreeName);
            behavior->behaviorTreeJson = paramString(component, "behaviorTreeJson", behavior->behaviorTreeJson);
            behavior->behaviorBlackboardJson = paramString(component, "behaviorBlackboardJson", behavior->behaviorBlackboardJson);
            if (!behavior->behaviorTreeJson.empty()) {
                authoring::behavior::Tree tree; authoring::behavior::Blackboard board; std::string treeError;
                if (tree.fromJson(behavior->behaviorTreeJson, &treeError) &&
                    (behavior->behaviorBlackboardJson.empty() || parseBehaviorBlackboard(behavior->behaviorBlackboardJson, board)))
                    (void)m_ai.setBehaviorTree(id, std::move(tree), std::move(board));
                else
                    core::Logger::instance().warn("Saved authored behavior tree could not be restored for entity " + std::to_string(id.value) + ": " + treeError);
            }
            behavior->moveSpeed = paramFloat(component, "moveSpeed", behavior->moveSpeed);
            behavior->sightRange = paramFloat(component, "sightRange", behavior->sightRange);
            behavior->patrolTarget = paramVec3(component, "patrolTarget", behavior->patrolTarget);
            break;
        }
        case core::ComponentKind::ClothWind: {
            auto* cloth = m_components.addComponent<core::ClothWindComponent>(id);
            if (cloth == nullptr) return;
            cloth->enabled = component.enabled;
            cloth->windSensitivity = paramFloat(component, "windSensitivity", cloth->windSensitivity);
            cloth->damping = paramFloat(component, "damping", cloth->damping);
            break;
        }
        case core::ComponentKind::PrefabInstance: {
            auto* instance = m_components.addComponent<core::PrefabInstanceComponent>(id);
            if (instance == nullptr) return;
            instance->enabled = component.enabled;
            instance->prefabGuid = paramString(component, "prefabGuid", instance->prefabGuid);
            instance->instanceGuid = paramString(component, "instanceGuid", instance->instanceGuid);
            instance->localNodeId = paramString(component, "localNodeId", instance->localNodeId);
            instance->parentNodeId = paramString(component, "parentNodeId", instance->parentNodeId);
            instance->parentEntity = core::EntityId{static_cast<std::uint64_t>(paramInt(component, "parentEntity", static_cast<std::int64_t>(instance->parentEntity.value)))};
            break;
        }
    }
}

namespace {
// Format-level material (level::LevelMaterial) -> engine parameters.
engine::MaterialParams levelMaterialToParams(const level::LevelMaterial& source) {
    engine::MaterialParams params;
    params.diffuseR = source.diffuseR; params.diffuseG = source.diffuseG;
    params.diffuseB = source.diffuseB; params.diffuseA = source.diffuseA;
    params.ambientR = source.ambientR; params.ambientG = source.ambientG; params.ambientB = source.ambientB;
    params.specularR = source.specularR; params.specularG = source.specularG; params.specularB = source.specularB;
    params.emissiveR = source.emissiveR; params.emissiveG = source.emissiveG; params.emissiveB = source.emissiveB;
    params.shininess = source.shininess;
    params.wireframe = source.wireframe;
    params.lighting = source.lighting;
    params.backfaceCulling = source.backfaceCulling;
    params.transparent = source.transparent;
    for (int layer = 0; layer < 4; ++layer) params.setTextureLayer(layer, source.textureLayers[layer]);
    return params;
}
} // namespace

bool IrrlichtSceneService::loadELevelFile(const std::string& filePath, std::string* outError) {
    level::LevelDocument document;
    const auto dot = filePath.rfind('.');
    std::string levelExtension = dot == std::string::npos ? std::string{} : filePath.substr(dot);
    std::transform(levelExtension.begin(), levelExtension.end(), levelExtension.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const bool cooked = levelExtension == ".elbin";
    if (cooked) {
        std::ifstream in(core::pathFromUtf8(filePath), std::ios::binary);
        if (!in.is_open()) {
            if (outError) *outError = "Cannot open .elbin file: " + filePath;
            return false;
        }
        std::string bytes{std::istreambuf_iterator<char>(in), {}};
        const auto* data = reinterpret_cast<const std::byte*>(bytes.data());
        if (!level::elbin::parse({data, bytes.size()}, document, outError)) return false;
    } else if (!level::loadELevel(core::pathFromUtf8(filePath), document, &m_scriptRegistry, outError)) {
        return false;
    }

    // Validate all potentially failing terrain payloads before destroying the
    // currently open scene. TerrainService without an Irrlicht attachment is a
    // safe parser/validator and makes the scene load transactional for these fields.
    if (!document.terrain.heightData.empty() || !document.terrain.paintData.empty()) {
        TerrainService validationTerrain;
        if (!document.terrain.heightData.empty() && !validationTerrain.deserializeHeights(document.terrain.heightData)) {
            if (outError) *outError = "The .elevel terrain height data is malformed or has an invalid sample count.";
            return false;
        }
        if (!document.terrain.paintData.empty() && !validationTerrain.deserializePaintLayers(document.terrain.paintData)) {
            if (outError) *outError = "The .elevel terrain paint data is malformed or has an invalid sample count.";
            return false;
        }
    }

    clearScene();
    m_levelGuid = document.levelGuid;
    m_levelEvents = document.events;
    EnvironmentSettings environment;
    environment.timeOfDay = document.environment.timeOfDay;
    environment.fogStart = document.environment.fogStart;
    environment.fogEnd = document.environment.fogEnd;
    environment.fogDensity = document.environment.fogDensity;
    environment.fogEnabled = document.environment.fogEnabled;
    environment.fogR = document.environment.fogR;
    environment.fogG = document.environment.fogG;
    environment.fogB = document.environment.fogB;
    environment.wind = document.environment.wind;
    applyEnvironment(environment);
    m_terrain.setVisible(document.terrain.visible);
    if (!document.terrain.heightData.empty() && !m_terrain.deserializeHeights(document.terrain.heightData)) {
        if (outError) *outError = "The .elevel terrain height data is malformed or has an invalid sample count.";
        return false;
    }
    if (!document.terrain.paintData.empty() && !m_terrain.deserializePaintLayers(document.terrain.paintData)) {
        if (outError) *outError = "The .elevel terrain paint data is malformed or has an invalid sample count.";
        return false;
    }
    m_scriptComponents.clear();
    m_csspStrideHints.clear();

    // Layer definitions come first so entities can reference them.
    for (const auto& layer : document.layers) {
        const auto created = createLayer(layer.name, core::LayerId{layer.id});
        if (created.isValid()) {
            (void)setLayerVisible(created, layer.visible);
            (void)setLayerFrozen(created, layer.frozen);
        }
    }

    for (const auto& entity : document.entities) {
        const core::EntityId created = createEntity(
            static_cast<EntityKind>(entity.kind),
            entity.name,
            core::LayerId{entity.layerId},
            entity.transform,
            entity.visible,
            core::EntityId{entity.id},
            entity.assetPath);
        if (!created.isValid()) continue;
        if (entity.parentId != 0)
            (void)setEntityParent(created, core::EntityId{entity.parentId});
        if (entity.material)
            (void)setEntityMaterial(created, levelMaterialToParams(*entity.material));
        for (const auto& component : entity.components)
            applyLevelComponent(created, component);
        if (!entity.script.classGuid.isZero())
            m_scriptComponents.emplace(created, entity.script);
        if (entity.strideHint != 0)
            m_csspStrideHints.emplace(created, entity.strideHint);
    }

    // 2D tilemaps go to the scene2D pixel-space TileMap2D.
    for (const auto& tilemap : document.tilemaps) {
        auto& target = m_scene2D.tileMap();
        if (static_cast<int>(tilemap.width) != target.cols() ||
            static_cast<int>(tilemap.height) != target.rows()) {
            target = TileMap2D(static_cast<int>(tilemap.width), static_cast<int>(tilemap.height),
                               static_cast<int>(tilemap.cellSizePx));
        }
        for (std::uint32_t y = 0; y < tilemap.height; ++y)
            for (std::uint32_t x = 0; x < tilemap.width; ++x) {
                const auto& cell = tilemap.cells[y * tilemap.width + x];
                TileCell2D decoded;
                decoded.tileId = cell.tileId;
                decoded.bitmask = cell.bitmask;
                decoded.physicsSolid = (cell.flags & 1u) != 0;
                decoded.oneWayPlatform = (cell.flags & 2u) != 0;
                decoded.navWalkable = (cell.flags & 4u) == 0;
                target.setTileCell(static_cast<int>(x), static_cast<int>(y), decoded);
            }
    }

    if (!m_defaultLayerId.isValid()) {
        m_defaultLayerId = createLayer("Main");
    }
    rebuildAINavMesh();
    return true;
}
#endif

bool IrrlichtSceneService::isEntityEffectivelyVisible(core::EntityId entityId) const {
    auto entIt = m_entities.find(entityId);
    if (entIt == m_entities.end() || !entIt->second.visible) return false;
    if (auto layerIt = m_layers.find(entIt->second.layerId); layerIt != m_layers.end()) {
        return layerIt->second.visible;
    }
    return true;
}

bool IrrlichtSceneService::computeRayFromScreen(
    int physicalX,
    int physicalY,
    core::Vec3& outOrigin,
    core::Vec3& outDir,
    irr::scene::ICameraSceneNode* cameraOverride
) const {
    if (m_smgr == nullptr) return false;
    irr::scene::ICameraSceneNode* cam = cameraOverride ? cameraOverride : m_smgr->getActiveCamera();
    if (cam == nullptr) return false;
    irr::scene::ISceneCollisionManager* collMgr = m_smgr->getSceneCollisionManager();
    if (collMgr == nullptr) return false;

    const irr::core::line3d<irr::f32> ray = collMgr->getRayFromScreenCoordinates(
        irr::core::position2d<irr::s32>(physicalX, physicalY),
        cam
    );
    irr::core::vector3df dir = ray.getVector();
    dir.normalize();
    outOrigin = {ray.start.X, ray.start.Y, ray.start.Z};
    outDir = {dir.X, dir.Y, dir.Z};
    return true;
}

core::EntityId IrrlichtSceneService::pickEntityAtScreenPos(
    int physicalX,
    int physicalY,
    irr::scene::ICameraSceneNode* cameraOverride
) const {
    if (m_smgr == nullptr) return {};
    irr::scene::ICameraSceneNode* cam = cameraOverride ? cameraOverride : m_smgr->getActiveCamera();
    if (cam == nullptr) return {};

    irr::scene::ISceneCollisionManager* collMgr = m_smgr->getSceneCollisionManager();
    if (collMgr == nullptr) return {};

    const irr::core::line3d<irr::f32> ray = collMgr->getRayFromScreenCoordinates(
        irr::core::position2d<irr::s32>(physicalX, physicalY),
        cam
    );

    irr::core::vector3df hitPoint;
    irr::core::triangle3df hitTriangle;
    irr::scene::ISceneNode* hitNode = collMgr->getSceneNodeAndCollisionPointFromRay(
        ray,
        hitPoint,
        hitTriangle,
        kPickableIdMask,
        nullptr,
        false
    );

    if (hitNode == nullptr) return {};

    const core::EntityId pickedId = resolveEntityFromNode(hitNode);
    if (!pickedId.isValid()) return {};

    if (auto entOpt = getEntity(pickedId)) {
        if (auto layerOpt = getLayer(entOpt->layerId); layerOpt && layerOpt->frozen) {
            return {};
        }
    }
    return pickedId;
}

GizmoAxis IrrlichtSceneService::pickGizmoAxis(
    core::EntityId selectedId,
    int physicalX,
    int physicalY,
    irr::scene::ICameraSceneNode* cameraOverride
) const {
    if (m_smgr == nullptr || !selectedId.isValid()) return GizmoAxis::None;
    irr::scene::ICameraSceneNode* cam = cameraOverride ? cameraOverride : m_smgr->getActiveCamera();
    if (cam == nullptr) return GizmoAxis::None;
    auto nodeIt = m_entityToNode.find(selectedId);
    if (nodeIt == m_entityToNode.end() || nodeIt->second == nullptr) return GizmoAxis::None;

    core::Vec3 ro, rd;
    if (!computeRayFromScreen(physicalX, physicalY, ro, rd, cam)) return GizmoAxis::None;

    const irr::core::vector3df rayOrigin(ro.x, ro.y, ro.z);
    const irr::core::vector3df rayDir(rd.x, rd.y, rd.z);
    const irr::core::vector3df origin = nodeIt->second->getAbsolutePosition();

    const float camDist = (cam->getAbsolutePosition() - origin).getLength();
    const float axisLen = std::clamp(camDist * 0.16f, 1.6f, 5.5f);
    const float threshold = std::clamp(camDist * 0.032f, 0.25f, 0.85f);

    const float dX = distanceBetweenRayAndSegment(rayOrigin, rayDir, origin, origin + irr::core::vector3df(axisLen, 0, 0));
    const float dY = distanceBetweenRayAndSegment(rayOrigin, rayDir, origin, origin + irr::core::vector3df(0, axisLen, 0));
    const float dZ = distanceBetweenRayAndSegment(rayOrigin, rayDir, origin, origin + irr::core::vector3df(0, 0, axisLen));

    float best = threshold;
    GizmoAxis hit = GizmoAxis::None;
    if (dX < best) { best = dX; hit = GizmoAxis::X; }
    if (dY < best) { best = dY; hit = GizmoAxis::Y; }
    if (dZ < best) { hit = GizmoAxis::Z; }
    return hit;
}

void IrrlichtSceneService::updateDemoAnimation(float deltaSec, bool spinDefaultCube) {
    if (!spinDefaultCube || !m_demoCubeId.isValid()) return;
    auto it = m_entities.find(m_demoCubeId);
    if (it == m_entities.end()) return;

    it->second.transform.rotationEulerDeg.y += 18.0f * deltaSec;
    if (it->second.transform.rotationEulerDeg.y >= 360.0f) {
        it->second.transform.rotationEulerDeg.y -= 360.0f;
    }

    if (auto nodeIt = m_entityToNode.find(m_demoCubeId); nodeIt != m_entityToNode.end() && nodeIt->second != nullptr) {
        applyTransformToNode(nodeIt->second, it->second.transform);
    }
}

void IrrlichtSceneService::renderSelectionHighlight(
    core::EntityId selectedId,
    GizmoMode gizmoMode,
    GizmoAxis hotAxis
) const {
    if (m_driver == nullptr || !selectedId.isValid()) return;

    auto nodeIt = m_entityToNode.find(selectedId);
    if (nodeIt == m_entityToNode.end() || nodeIt->second == nullptr) return;

    irr::scene::ISceneNode* node = nodeIt->second;
    node->updateAbsolutePosition();

    irr::video::SMaterial overlayMat;
    overlayMat.Lighting = false;
    overlayMat.Thickness = 2.0f;
    overlayMat.ZWriteEnable = false;
    m_driver->setMaterial(overlayMat);

    irr::core::aabbox3df box = node->getBoundingBox();
    if (box.getExtent().getLengthSQ() < 0.001f) {
        box = irr::core::aabbox3df(-0.45f, -0.45f, -0.45f, 0.45f, 0.45f, 0.45f);
    }
    m_driver->setTransform(irr::video::ETS_WORLD, node->getAbsoluteTransformation());
    m_driver->draw3DBox(box, irr::video::SColor(255, 240, 145, 48));

    if (gizmoMode != GizmoMode::Select) {
        irr::video::SMaterial gizmoMat;
        gizmoMat.Lighting = false;
        gizmoMat.Thickness = 3.5f;
        gizmoMat.ZBuffer = irr::video::ECFN_ALWAYS;
        m_driver->setMaterial(gizmoMat);

        const irr::core::vector3df origin = node->getAbsolutePosition();
        irr::core::matrix4 originWorld;
        originWorld.setTranslation(origin);
        m_driver->setTransform(irr::video::ETS_WORLD, originWorld);

        float axisLen = 2.2f;
        if (m_smgr && m_smgr->getActiveCamera()) {
            const float camDist = (m_smgr->getActiveCamera()->getAbsolutePosition() - origin).getLength();
            axisLen = std::clamp(camDist * 0.16f, 1.6f, 5.5f);
        }

        const irr::video::SColor colX = (hotAxis == GizmoAxis::X)
            ? irr::video::SColor(255, 255, 235, 90) : irr::video::SColor(255, 230, 72, 72);
        const irr::video::SColor colY = (hotAxis == GizmoAxis::Y)
            ? irr::video::SColor(255, 255, 235, 90) : irr::video::SColor(255, 86, 210, 96);
        const irr::video::SColor colZ = (hotAxis == GizmoAxis::Z)
            ? irr::video::SColor(255, 255, 235, 90) : irr::video::SColor(255, 76, 146, 235);

        m_driver->draw3DLine({0.0f, 0.0f, 0.0f}, {axisLen, 0.0f, 0.0f}, colX);
        m_driver->draw3DLine({0.0f, 0.0f, 0.0f}, {0.0f, axisLen, 0.0f}, colY);
        m_driver->draw3DLine({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, axisLen}, colZ);
    }
}

SceneStats IrrlichtSceneService::collectStats() const {
    SceneStats stats;
    stats.entityCount = m_entities.size();
    stats.activeAudioTriggers = m_audio.activeTriggers().size();
    stats.activeAudioBackend = m_audio.activeBackendName();
    if (m_driver != nullptr) {
        stats.fps = m_driver->getFPS();
        stats.primitiveCount = static_cast<int>(m_driver->getPrimitiveCountDrawn());
    }
    return stats;
}

irr::scene::ISceneNode* IrrlichtSceneService::spawnIrrlichtNode(SceneEntityRecord& record) {
    if (m_smgr == nullptr) return nullptr;

    irr::scene::ISceneNode* rootNode = nullptr;

    switch (record.kind) {
        case EntityKind::Cube: {
            auto* meshNode = m_smgr->addCubeSceneNode(2.0f, nullptr, kPickableIdMask);
            if (meshNode != nullptr) {
                if (auto* sel = m_smgr->createTriangleSelector(meshNode->getMesh(), meshNode)) {
                    meshNode->setTriangleSelector(sel);
                    sel->drop();
                }
                rootNode = meshNode;
            }
            break;
        }
        case EntityKind::Sphere: {
            auto* meshNode = m_smgr->addSphereSceneNode(1.0f, 24, nullptr, kPickableIdMask);
            if (meshNode != nullptr) {
                if (auto* sel = m_smgr->createTriangleSelector(meshNode->getMesh(), meshNode)) {
                    meshNode->setTriangleSelector(sel);
                    sel->drop();
                }
                rootNode = meshNode;
            }
            break;
        }
        case EntityKind::Cylinder: {
            irr::scene::IMesh* cylMesh = m_smgr->getGeometryCreator()->createCylinderMesh(
                0.85f, 2.0f, 18, irr::video::SColor(255, 255, 255, 255)
            );
            if (cylMesh != nullptr) {
                auto* meshNode = m_smgr->addMeshSceneNode(cylMesh, nullptr, kPickableIdMask);
                cylMesh->drop();
                if (meshNode != nullptr) {
                    if (auto* sel = m_smgr->createTriangleSelector(meshNode->getMesh(), meshNode)) {
                        meshNode->setTriangleSelector(sel);
                        sel->drop();
                    }
                    rootNode = meshNode;
                }
            }
            break;
        }
        case EntityKind::Plane: {
            irr::scene::IMesh* planeMesh = m_smgr->getGeometryCreator()->createPlaneMesh(
                irr::core::dimension2d<irr::f32>(4.0f, 4.0f),
                irr::core::dimension2d<irr::u32>(2, 2)
            );
            if (planeMesh != nullptr) {
                auto* meshNode = m_smgr->addMeshSceneNode(planeMesh, nullptr, kPickableIdMask);
                planeMesh->drop();
                if (meshNode != nullptr) {
                    if (auto* sel = m_smgr->createTriangleSelector(meshNode->getMesh(), meshNode)) {
                        meshNode->setTriangleSelector(sel);
                        sel->drop();
                    }
                    rootNode = meshNode;
                }
            }
            break;
        }
        case EntityKind::WaterVolume: {
            irr::scene::IMesh* waterMesh = m_smgr->getGeometryCreator()->createPlaneMesh(
                irr::core::dimension2d<irr::f32>(10.0f, 10.0f),
                irr::core::dimension2d<irr::u32>(10, 10)
            );
            if (waterMesh != nullptr) {
                auto* waterNode = m_smgr->addWaterSurfaceSceneNode(
                    waterMesh, 0.14f, 260.0f, 1.6f, nullptr, kPickableIdMask
                );
                waterMesh->drop();
                if (waterNode != nullptr) {
                    if (auto* sel = m_smgr->createTriangleSelectorFromBoundingBox(waterNode)) {
                        waterNode->setTriangleSelector(sel);
                        sel->drop();
                    }
                    rootNode = waterNode;
                }
            }
            break;
        }
        case EntityKind::ParticleEmitter: {
            auto* ps = m_smgr->addParticleSystemSceneNode(false, nullptr, kNonPickableId);
            if (ps != nullptr) {
                auto* em = ps->createBoxEmitter(
                    irr::core::aabbox3d<irr::f32>(-0.5f, 0.0f, -0.5f, 0.5f, 0.4f, 0.5f),
                    irr::core::vector3df(0.0f, 0.004f, 0.0f),
                    18, 36,
                    irr::video::SColor(0, 255, 165, 65),
                    irr::video::SColor(0, 255, 225, 120),
                    700, 1600, 12,
                    irr::core::dimension2df(0.18f, 0.18f),
                    irr::core::dimension2df(0.42f, 0.42f)
                );
                ps->setEmitter(em);
                em->drop();
                auto* paf = ps->createFadeOutParticleAffector();
                ps->addAffector(paf);
                paf->drop();
                ps->setMaterialFlag(irr::video::EMF_LIGHTING, false);
                ps->setMaterialFlag(irr::video::EMF_ZWRITE_ENABLE, false);
                ps->setMaterialType(irr::video::EMT_TRANSPARENT_ADD_COLOR);

                auto* helper = m_smgr->addCubeSceneNode(0.55f, ps, kPickableIdMask);
                if (helper != nullptr) {
                    helper->setMaterialFlag(irr::video::EMF_LIGHTING, false);
                    helper->setMaterialFlag(irr::video::EMF_WIREFRAME, true);
                    if (auto* sel = m_smgr->createTriangleSelectorFromBoundingBox(helper)) {
                        helper->setTriangleSelector(sel);
                        sel->drop();
                    }
                    m_nodeToEntity.emplace(helper, record.id);
                }
                rootNode = ps;
            }
            break;
        }
        case EntityKind::Decal: {
            irr::scene::IMesh* decalMesh = m_smgr->getGeometryCreator()->createPlaneMesh(
                irr::core::dimension2d<irr::f32>(2.4f, 2.4f),
                irr::core::dimension2d<irr::u32>(1, 1)
            );
            if (decalMesh != nullptr) {
                auto* meshNode = m_smgr->addMeshSceneNode(decalMesh, nullptr, kPickableIdMask);
                decalMesh->drop();
                if (meshNode != nullptr) {
                    if (auto* sel = m_smgr->createTriangleSelectorFromBoundingBox(meshNode)) {
                        meshNode->setTriangleSelector(sel);
                        sel->drop();
                    }
                    rootNode = meshNode;
                }
            }
            break;
        }
        case EntityKind::MeshAsset: {
            irr::scene::IAnimatedMesh* loaded = !record.assetPath.empty()
                ? m_smgr->getMesh(record.assetPath.c_str())
                : nullptr;
            if (loaded != nullptr) {
                auto* meshNode = m_smgr->addAnimatedMeshSceneNode(loaded, nullptr, kPickableIdMask);
                if (meshNode != nullptr) {
                    if (auto* sel = m_smgr->createTriangleSelector(meshNode->getMesh(), meshNode)) {
                        meshNode->setTriangleSelector(sel);
                        sel->drop();
                    }
                    rootNode = meshNode;
                }
            } else {
                auto* fallback = m_smgr->addCubeSceneNode(1.6f, nullptr, kPickableIdMask);
                if (fallback != nullptr) {
                    if (auto* sel = m_smgr->createTriangleSelector(fallback->getMesh(), fallback)) {
                        fallback->setTriangleSelector(sel);
                        sel->drop();
                    }
                    rootNode = fallback;
                }
            }
            break;
        }
        case EntityKind::PointLight: {
            auto* lightNode = m_smgr->addLightSceneNode(
                nullptr,
                irr::core::vector3df(0.0f, 0.0f, 0.0f),
                irr::video::SColorf(1.0f, 0.96f, 0.90f, 1.0f),
                55.0f,
                kNonPickableId
            );
            if (lightNode != nullptr) {
                lightNode->setLightType(irr::video::ELT_POINT);
                auto* bulb = m_smgr->addSphereSceneNode(0.28f, 12, lightNode, kPickableIdMask);
                if (bulb != nullptr) {
                    bulb->setMaterialFlag(irr::video::EMF_LIGHTING, false);
                    bulb->getMaterial(0).EmissiveColor = irr::video::SColor(255, 255, 225, 130);
                    m_smgr->getMeshManipulator()->setVertexColors(
                        bulb->getMesh(),
                        irr::video::SColor(255, 255, 225, 130)
                    );
                    if (auto* sel = m_smgr->createTriangleSelector(bulb->getMesh(), bulb)) {
                        bulb->setTriangleSelector(sel);
                        sel->drop();
                    }
                    m_nodeToEntity.emplace(bulb, record.id);
                }
                rootNode = lightNode;
            }
            break;
        }
        case EntityKind::Empty: {
            auto* emptyNode = m_smgr->addEmptySceneNode(nullptr, kNonPickableId);
            if (emptyNode != nullptr) {
                auto* helper = m_smgr->addCubeSceneNode(0.6f, emptyNode, kPickableIdMask);
                if (helper != nullptr) {
                    helper->setMaterialFlag(irr::video::EMF_LIGHTING, false);
                    helper->setMaterialFlag(irr::video::EMF_WIREFRAME, true);
                    m_smgr->getMeshManipulator()->setVertexColors(
                        helper->getMesh(),
                        irr::video::SColor(255, 175, 185, 200)
                    );
                    if (auto* sel = m_smgr->createTriangleSelectorFromBoundingBox(helper)) {
                        helper->setTriangleSelector(sel);
                        sel->drop();
                    }
                    m_nodeToEntity.emplace(helper, record.id);
                }
                rootNode = emptyNode;
            }
            break;
        }
    }

    if (rootNode != nullptr) {
        rootNode->setName(record.name.c_str());
    }
    return rootNode;
}

void IrrlichtSceneService::applyTransformToNode(
    irr::scene::ISceneNode* node,
    const core::Transform& transform
) const {
    if (node == nullptr) return;
    node->setPosition({transform.position.x, transform.position.y, transform.position.z});
    node->setRotation({transform.rotationEulerDeg.x, transform.rotationEulerDeg.y, transform.rotationEulerDeg.z});
    node->setScale({
        std::max(0.001f, transform.scale.x),
        std::max(0.001f, transform.scale.y),
        std::max(0.001f, transform.scale.z)
    });
    node->updateAbsolutePosition();
}

void IrrlichtSceneService::applyMaterialToNode(
    irr::scene::ISceneNode* node,
    const MaterialParams& mat
) const {
    if (node == nullptr) return;
    if (node->getType() == irr::scene::ESNT_LIGHT ||
        node->getType() == irr::scene::ESNT_EMPTY ||
        node->getType() == irr::scene::ESNT_PARTICLE_SYSTEM) {
        return;
    }

    const bool globalWire = core::CVarSystem::instance().getBool("r_wireframe", false);
    const irr::u32 matCount = node->getMaterialCount();
    for (irr::u32 i = 0; i < matCount; ++i) {
        irr::video::SMaterial& m = node->getMaterial(i);
        m.Lighting = mat.lighting;
        m.Wireframe = mat.wireframe || globalWire;
        m.BackfaceCulling = mat.backfaceCulling;
        m.FogEnable = m_environment.fogEnabled;
        m.NormalizeNormals = true;
        m.ColorMaterial = irr::video::ECM_NONE;
        m.DiffuseColor = irr::video::SColor(
            std::clamp(mat.diffuseA, 0, 255),
            std::clamp(mat.diffuseR, 0, 255),
            std::clamp(mat.diffuseG, 0, 255),
            std::clamp(mat.diffuseB, 0, 255)
        );
        m.AmbientColor = irr::video::SColor(
            255,
            std::clamp(mat.ambientR, 0, 255),
            std::clamp(mat.ambientG, 0, 255),
            std::clamp(mat.ambientB, 0, 255)
        );
        m.SpecularColor = irr::video::SColor(
            255,
            std::clamp(mat.specularR, 0, 255),
            std::clamp(mat.specularG, 0, 255),
            std::clamp(mat.specularB, 0, 255)
        );
        m.EmissiveColor = irr::video::SColor(
            255,
            std::clamp(mat.emissiveR, 0, 255),
            std::clamp(mat.emissiveG, 0, 255),
            std::clamp(mat.emissiveB, 0, 255)
        );
        m.Shininess = mat.shininess;
        m.MaterialType = mat.transparent ? irr::video::EMT_TRANSPARENT_ADD_COLOR : irr::video::EMT_SOLID;

        for (int layer = 0; layer < 4; ++layer) {
            const std::string& path = mat.textureLayer(layer);
            if (path.empty() || m_driver == nullptr) continue;
            if (irr::video::ITexture* tex = m_driver->getTexture(path.c_str()))
                m.setTexture(static_cast<irr::u32>(layer), tex);
        }
    }
}

void IrrlichtSceneService::applyVisibilityToNode(const SceneEntityRecord& record) const {
    auto nodeIt = m_entityToNode.find(record.id);
    if (nodeIt == m_entityToNode.end() || nodeIt->second == nullptr) return;
    nodeIt->second->setVisible(isEntityEffectivelyVisible(record.id));
}

core::EntityId IrrlichtSceneService::resolveEntityFromNode(irr::scene::ISceneNode* node) const {
    irr::scene::ISceneNode* cursor = node;
    while (cursor != nullptr) {
        if (auto it = m_nodeToEntity.find(cursor); it != m_nodeToEntity.end()) {
            return it->second;
        }
        cursor = cursor->getParent();
    }
    return {};
}

} // namespace irrcry::engine
