#include "core/Utf8Path.h"
#include "level/ELevel.h"
#include "core/Json.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace irrcry::level {
namespace {
using core::json::Value;

constexpr std::uint16_t ValidSectorSizes[] = {64, 128};

std::string quoted(std::string_view text) {
    std::string out = "\"";
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buffer;
                } else {
                    out += c;
                }
        }
    }
    out += '"';
    return out;
}

bool requireString(const Value& node, std::string_view key, std::string& out, std::string* error) {
    if (!core::json::asString(node.get(key), out)) {
        if (error) *error = std::string("missing or invalid string field '") + std::string(key) + "'";
        return false;
    }
    return true;
}

[[nodiscard]] std::vector<int> intArray(const Value* node, std::size_t expected) {
    std::vector<int> out;
    if (node == nullptr || !node->isArray() || node->array().size() != expected) return out;
    for (const auto& item : node->array()) {
        if (!item.isNumber()) return {};
        out.push_back(static_cast<int>(item.number()));
    }
    return out;
}

bool parseLevelMaterial(const Value& node, LevelMaterial& out, std::string* error) {
    if (!node.isObject()) {
        if (error) *error = "material must be an object";
        return false;
    }
    if (const auto* layers = node.get("textureLayers"); layers != nullptr && layers->isArray())
        for (std::size_t i = 0; i < 4 && i < layers->array().size(); ++i)
            if (layers->array()[i].isString()) out.textureLayers[i] = layers->array()[i].string();
    auto channel3 = [&](const char* key, int& r, int& g, int& b) {
        const auto v = intArray(node.get(key), 3);
        if (v.size() == 3) { r = v[0]; g = v[1]; b = v[2]; }
    };
    const auto diffuse = intArray(node.get("diffuse"), 4);
    if (diffuse.size() == 4) {
        out.diffuseR = diffuse[0]; out.diffuseG = diffuse[1];
        out.diffuseB = diffuse[2]; out.diffuseA = diffuse[3];
    }
    channel3("ambient", out.ambientR, out.ambientG, out.ambientB);
    channel3("specular", out.specularR, out.specularG, out.specularB);
    channel3("emissive", out.emissiveR, out.emissiveG, out.emissiveB);
    if (const auto* shininess = node.get("shininess"); shininess != nullptr && shininess->isNumber())
        out.shininess = static_cast<float>(shininess->number());
    auto flag = [&](const char* key, bool& value) {
        if (const auto* f = node.get(key); f != nullptr && f->isBool()) value = f->boolean();
    };
    flag("wireframe", out.wireframe);
    flag("lighting", out.lighting);
    flag("backfaceCulling", out.backfaceCulling);
    flag("transparent", out.transparent);
    return true;
}

[[nodiscard]] std::vector<float> numberArray(const Value* node, std::size_t expected) {
    std::vector<float> out;
    if (node == nullptr || !node->isArray() || node->array().size() != expected) return out;
    for (const auto& item : node->array()) {
        if (!item.isNumber()) return {};
        out.push_back(static_cast<float>(item.number()));
    }
    return out;
}

void appendVec3(std::ostringstream& out, const char* key, core::Vec3 value) {
    out << "    \"" << key << "\": [" << value.x << ", " << value.y << ", " << value.z << "]";
}

[[nodiscard]] ComponentParamValue inferComponentParam(const Value& value) {
    ComponentParamValue param;
    if (value.isBool()) { param.kind = ComponentParamValue::Kind::Bool; param.boolValue = value.boolean(); }
    else if (value.isNumber()) {
        const double number = value.number();
        if (number == std::floor(number) && std::abs(number) < 9.0e15) {
            param.kind = ComponentParamValue::Kind::Int;
            param.intValue = static_cast<std::int64_t>(number);
        } else {
            param.kind = ComponentParamValue::Kind::Float;
            param.floatValue = static_cast<float>(number);
        }
    } else if (value.isString()) {
        assetfmt::Guid guid;
        if (assetfmt::Guid::parseUuid(value.string(), guid)) {
            param.kind = ComponentParamValue::Kind::Guid;
            param.guidValue = guid;
        } else {
            param.kind = ComponentParamValue::Kind::String;
            param.textValue = value.string();
        }
    } else if (value.isArray() && value.array().size() == 3) {
        bool ok = true;
        for (const auto& item : value.array()) if (!item.isNumber()) ok = false;
        if (ok) {
            param.kind = ComponentParamValue::Kind::Vec3;
            param.vec3Value = {static_cast<float>(value.array()[0].number()),
                               static_cast<float>(value.array()[1].number()),
                               static_cast<float>(value.array()[2].number())};
        }
    }
    return param;
}

[[nodiscard]] scripting::ScriptValue inferScriptValue(const Value& value) {
    if (value.isBool()) return scripting::ScriptValue::makeBool(value.boolean());
    if (value.isString()) {
        assetfmt::Guid guid;
        if (assetfmt::Guid::parseUuid(value.string(), guid)) return scripting::ScriptValue::makeAssetGuid(guid);
        return scripting::ScriptValue::makeBool(false); // strings are not a script property type
    }
    if (value.isNumber()) {
        const double number = value.number();
        if (number == std::floor(number) && std::abs(number) < 9.0e15) {
            scripting::ScriptValue v;
            v.type = scripting::ScriptPropertyType::Int;
            v.intValue = static_cast<std::int64_t>(number);
            return v;
        }
        return scripting::ScriptValue::makeFloat(static_cast<float>(number));
    }
    if (value.isArray()) {
        std::vector<float> numbers;
        for (const auto& item : value.array()) {
            if (!item.isNumber()) return scripting::ScriptValue::makeBool(false);
            numbers.push_back(static_cast<float>(item.number()));
        }
        if (numbers.size() == 2) return scripting::ScriptValue::makeVec2({numbers[0], numbers[1]});
        if (numbers.size() == 3) return scripting::ScriptValue::makeVec3({numbers[0], numbers[1], numbers[2]});
    }
    return scripting::ScriptValue::makeBool(false);
}

bool parseScriptComponent(const Value& node, scripting::ScriptComponentData& out,
                          const scripting::ScriptBindingRegistry* registry, std::string* error) {
    std::string classGuidText;
    if (!requireString(node, "classGuid", classGuidText, error)) return false;
    if (!assetfmt::Guid::parseUuid(classGuidText, out.classGuid)) {
        if (error) *error = "script classGuid is not a valid UUID";
        return false;
    }
    std::string backendText;
    if (!requireString(node, "backend", backendText, error)) return false;
    if (backendText == "lua") out.backend = scripting::ScriptBackend::Lua;
    else if (backendText == "cpp") out.backend = scripting::ScriptBackend::NativeCpp;
    else {
        if (error) *error = "unknown script backend: " + backendText;
        return false;
    }
    if (const auto* stride = node.get("strideHint"); stride != nullptr && stride->isNumber()) {
        const auto value = static_cast<int>(stride->number());
        if (value != 0 && value != 1 && value != 2 && value != 4 && value != 8) {
            if (error) *error = "strideHint must be 0 (auto) or 1/2/4/8";
            return false;
        }
        out.strideHint = static_cast<std::uint8_t>(value);
    }
    const auto* properties = node.get("properties");
    if (properties != nullptr && properties->isObject()) {
        std::shared_ptr<const scripting::ScriptClassDefinition> klass;
        if (registry != nullptr) klass = registry->find(out.classGuid);
        for (const auto& [name, valueNode] : properties->object()) {
            if (klass != nullptr) {
                const auto field = registry->findField(*klass, name);
                if (!field) {
                    if (error) *error = "class " + klass->name + " has no SerializeField '" + name + "'";
                    return false;
                }
                auto value = scripting::parseValue(field->type, core::json::dump(valueNode));
                if (!value) {
                    if (error) *error = "script property '" + name + "' does not match type " + scripting::toString(field->type);
                    return false;
                }
                out.properties.emplace_back(name, *value);
            } else {
                out.properties.emplace_back(name, inferScriptValue(valueNode));
            }
        }
    }
    return true;
}

bool parseEntity(const Value& node, LevelEntity& out,
                const scripting::ScriptBindingRegistry* registry, std::string* error) {
    const auto* idNode = node.get("id");
    if (idNode == nullptr || !idNode->isNumber() || idNode->number() <= 0 || idNode->number() > 9.0e18) {
        if (error) *error = "entity id must be a positive integer";
        return false;
    }
    out.id = static_cast<std::uint64_t>(idNode->number());
    (void)requireString(node, "name", out.name, error);
    if (const auto* kind = node.get("kind"); kind != nullptr && kind->isNumber())
        out.kind = static_cast<std::uint32_t>(kind->number());
    if (const auto* layer = node.get("layerId"); layer != nullptr && layer->isNumber())
        out.layerId = static_cast<std::uint64_t>(layer->number());
    if (const auto* transform = node.get("transform")) {
        const auto position = numberArray(transform->get("position"), 3);
        const auto rotation = numberArray(transform->get("rotationEulerDeg"), 3);
        const auto scale = numberArray(transform->get("scale"), 3);
        if (position.size() == 3) out.transform.position = {position[0], position[1], position[2]};
        if (rotation.size() == 3) out.transform.rotationEulerDeg = {rotation[0], rotation[1], rotation[2]};
        if (scale.size() == 3) out.transform.scale = {scale[0], scale[1], scale[2]};
    }
    if (const auto* visible = node.get("visible"); visible != nullptr && visible->isBool())
        out.visible = visible->boolean();
    if (const auto* parent = node.get("parentId"); parent != nullptr && parent->isNumber())
        out.parentId = static_cast<std::uint64_t>(parent->number());
    (void)core::json::asString(node.get("assetPath"), out.assetPath);
    if (const auto* material = node.get("material"); material != nullptr && material->isObject()) {
        LevelMaterial parsed;
        if (!parseLevelMaterial(*material, parsed, error)) return false;
        out.material = std::move(parsed);
    }
    (void)core::json::asString(node.get("sortingLayer"), out.sortingLayer);
    if (const auto* order = node.get("orderInLayer"); order != nullptr && order->isNumber())
        out.orderInLayer = static_cast<std::int32_t>(order->number());
    if (const auto* ySort = node.get("ySort"); ySort != nullptr && ySort->isBool())
        out.ySort = ySort->boolean();
    if (const auto* stride = node.get("strideHint"); stride != nullptr && stride->isNumber()) {
        const auto value = static_cast<int>(stride->number());
        if (value != 0 && value != 1 && value != 2 && value != 4 && value != 8) {
            if (error) *error = "entity strideHint must be 0 (auto) or 1/2/4/8";
            return false;
        }
        out.strideHint = static_cast<std::uint8_t>(value);
    }
    if (const auto* components = node.get("components"); components != nullptr && components->isArray()) {
        for (const auto& componentNode : components->array()) {
            if (!componentNode.isObject()) {
                if (error) *error = "component entries must be objects";
                return false;
            }
            LevelComponent component;
            const auto* kind = componentNode.get("kind");
            if (kind == nullptr || !kind->isNumber()) {
                if (error) *error = "component entry requires a numeric kind";
                return false;
            }
            component.componentKind = static_cast<std::uint8_t>(kind->number());
            if (const auto* enabled = componentNode.get("enabled"); enabled != nullptr && enabled->isBool())
                component.enabled = enabled->boolean();
            if (const auto* params = componentNode.get("params"); params != nullptr && params->isObject()) {
                for (const auto& [name, value] : params->object())
                    component.params.emplace_back(name, inferComponentParam(value));
            }
            out.components.push_back(std::move(component));
        }
    }
    if (const auto* script = node.get("script"); script != nullptr && script->isObject()) {
        if (!parseScriptComponent(*script, out.script, registry, error)) return false;
    }
    if (const auto* prefab = node.get("prefab"); prefab != nullptr && prefab->isObject()) {
        std::string prefabGuidText;
        if (!requireString(*prefab, "guid", prefabGuidText, error)) return false;
        if (!assetfmt::Guid::parseUuid(prefabGuidText, out.prefabGuid)) {
            if (error) *error = "prefab guid is not a valid UUID";
            return false;
        }
        if (const auto* parent = prefab->get("parentId"); parent != nullptr && parent->isNumber())
            out.prefabParentId = static_cast<std::uint64_t>(parent->number());
        const auto* overrides = prefab->get("overrides");
        if (overrides != nullptr && overrides->isObject()) {
            for (const auto& [name, value] : overrides->object())
                out.prefabOverrides.emplace_back(name, inferScriptValue(value));
        }
    }
    return true;
}

bool parseTileMap(const Value& node, LevelTileMap& out, std::string* error) {
    if (!requireString(node, "name", out.name, error)) return false;
    const auto* cellSize = node.get("cellSizePx");
    const auto* width = node.get("width");
    const auto* height = node.get("height");
    if (cellSize == nullptr || !cellSize->isNumber() || width == nullptr || !width->isNumber() ||
        height == nullptr || !height->isNumber()) {
        if (error) *error = "tilemap requires numeric cellSizePx/width/height";
        return false;
    }
    out.cellSizePx = static_cast<std::uint32_t>(cellSize->number());
    out.width = static_cast<std::uint32_t>(width->number());
    out.height = static_cast<std::uint32_t>(height->number());
    if (out.width == 0 || out.height == 0 || out.width > 4096 || out.height > 4096) {
        if (error) *error = "tilemap dimensions are out of range";
        return false;
    }
    const auto* cells = node.get("cells");
    if (cells == nullptr || !cells->isArray() || cells->array().size() != static_cast<std::size_t>(out.width) * out.height) {
        if (error) *error = "tilemap cells array must hold width*height entries";
        return false;
    }
    out.cells.reserve(cells->array().size());
    for (const auto& cell : cells->array()) {
        LevelTileCell tile;
        if (cell.isObject()) {
            if (const auto* tileId = cell.get("tileId"); tileId != nullptr && tileId->isNumber())
                tile.tileId = static_cast<std::int32_t>(tileId->number());
            if (const auto* bitmask = cell.get("bitmask"); bitmask != nullptr && bitmask->isNumber())
                tile.bitmask = static_cast<std::uint8_t>(bitmask->number());
            if (const auto* flags = cell.get("flags"); flags != nullptr && flags->isNumber())
                tile.flags = static_cast<std::uint8_t>(flags->number());
        }
        out.cells.push_back(tile);
    }
    return true;
}

void serializeComponentParam(std::ostringstream& out, const ComponentParamValue& value) {
    switch (value.kind) {
        case ComponentParamValue::Kind::Int: out << value.intValue; break;
        case ComponentParamValue::Kind::Float: out << value.floatValue; break;
        case ComponentParamValue::Kind::Bool: out << (value.boolValue ? "true" : "false"); break;
        case ComponentParamValue::Kind::Vec3:
            out << "[" << value.vec3Value.x << ", " << value.vec3Value.y << ", " << value.vec3Value.z << "]";
            break;
        case ComponentParamValue::Kind::String: out << quoted(value.textValue); break;
        case ComponentParamValue::Kind::Guid: out << quoted(value.guidValue.toString()); break;
    }
}

void serializeScriptComponent(std::ostringstream& out, const scripting::ScriptComponentData& script) {
    out << "    \"script\": { \"classGuid\": " << quoted(script.classGuid.toString())
        << ", \"backend\": " << quoted(scripting::toString(script.backend))
        << ", \"strideHint\": " << static_cast<unsigned>(script.strideHint) << ", \"properties\": {";
    for (std::size_t i = 0; i < script.properties.size(); ++i) {
        out << (i == 0 ? "" : ", ") << quoted(script.properties[i].first) << ": "
            << scripting::serializeValue(script.properties[i].second);
    }
    out << "} },\n";
}

} // namespace

const char* toString(LevelMode mode) noexcept {
    switch (mode) {
        case LevelMode::ThreeD: return "3d";
        case LevelMode::TwoD: return "2d";
        case LevelMode::Hybrid: return "hybrid";
    }
    return "3d";
}

std::optional<LevelMode> parseLevelMode(std::string_view text) noexcept {
    if (text == "3d") return LevelMode::ThreeD;
    if (text == "2d") return LevelMode::TwoD;
    if (text == "hybrid") return LevelMode::Hybrid;
    return std::nullopt;
}

bool parseELevel(std::string_view json, LevelDocument& out,
                 const scripting::ScriptBindingRegistry* registry, std::string* error) {
    Value root;
    try {
        root = core::json::Parser(json).parse();
    } catch (const std::exception& e) {
        if (error) *error = std::string(".elevel JSON parse failed: ") + e.what();
        return false;
    }
    if (!root.isObject()) {
        if (error) *error = ".elevel root must be a JSON object";
        return false;
    }
    std::string format;
    if (!requireString(root, "format", format, error) || format != "irrcry.elevel") {
        if (error && error->empty()) *error = "unsupported .elevel format header";
        return false;
    }
    const auto* version = root.get("version");
    if (version == nullptr || !version->isNumber() || version->number() != 1.0) {
        if (error) *error = "unsupported .elevel version";
        return false;
    }
    LevelDocument document;
    std::string guidText;
    if (!requireString(root, "levelGuid", guidText, error)) return false;
    if (!assetfmt::Guid::parseUuid(guidText, document.levelGuid)) {
        if (error) *error = "levelGuid is not a valid UUID";
        return false;
    }
    if (!requireString(root, "name", document.name, error)) return false;
    std::string modeText;
    if (!requireString(root, "mode", modeText, error)) return false;
    const auto mode = parseLevelMode(modeText);
    if (!mode) {
        if (error) *error = "unknown level mode: " + modeText;
        return false;
    }
    document.mode = *mode;
    const auto* sectorSize = root.get("sectorSize");
    if (sectorSize == nullptr || !sectorSize->isNumber()) {
        if (error) *error = "level requires a numeric sectorSize";
        return false;
    }
    const auto sector = static_cast<std::uint16_t>(sectorSize->number());
    if (std::find(std::begin(ValidSectorSizes), std::end(ValidSectorSizes), sector) == std::end(ValidSectorSizes)) {
        if (error) *error = "sectorSize must be 64 or 128";
        return false;
    }
    document.sectorSize = sector;
    if (const auto* environment = root.get("environment"); environment && environment->isObject()) {
        auto& env = document.environment;
        auto assignFloat = [&](const char* key, float& destination) {
            if (const auto* value = environment->get(key); value && value->isNumber()) destination = static_cast<float>(value->number());
        };
        auto assignInt = [&](const char* key, int& destination) {
            if (const auto* value = environment->get(key); value && value->isNumber()) destination = static_cast<int>(value->number());
        };
        auto assignBool = [&](const char* key, bool& destination) {
            if (const auto* value = environment->get(key); value && value->isBool()) destination = value->boolean();
        };
        assignFloat("timeOfDay", env.timeOfDay); assignFloat("fogStart", env.fogStart);
        assignFloat("fogEnd", env.fogEnd); assignFloat("fogDensity", env.fogDensity);
        assignBool("fogEnabled", env.fogEnabled); assignInt("fogR", env.fogR);
        assignInt("fogG", env.fogG); assignInt("fogB", env.fogB);
        const auto wind = numberArray(environment->get("wind"), 3);
        if (wind.size() == 3) env.wind = {wind[0], wind[1], wind[2]};
    }
    if (const auto* terrain = root.get("terrain"); terrain && terrain->isObject()) {
        if (const auto* visible = terrain->get("visible"); visible && visible->isBool()) document.terrain.visible = visible->boolean();
        (void)core::json::asString(terrain->get("heightData"), document.terrain.heightData);
        (void)core::json::asString(terrain->get("paintData"), document.terrain.paintData);
    }
    if (const auto* entities = root.get("entities"); entities != nullptr && entities->isArray()) {
        for (const auto& entityNode : entities->array()) {
            if (!entityNode.isObject()) {
                if (error) *error = "entity entries must be objects";
                return false;
            }
            LevelEntity entity;
            if (!parseEntity(entityNode, entity, registry, error)) return false;
            document.entities.push_back(std::move(entity));
        }
    }
    if (const auto* tilemaps = root.get("tilemaps"); tilemaps != nullptr && tilemaps->isArray()) {
        for (const auto& tilemapNode : tilemaps->array()) {
            if (!tilemapNode.isObject()) {
                if (error) *error = "tilemap entries must be objects";
                return false;
            }
            LevelTileMap tilemap;
            if (!parseTileMap(tilemapNode, tilemap, error)) return false;
            document.tilemaps.push_back(std::move(tilemap));
        }
    }
    if (const auto* layerNode = root.get("layers"); layerNode != nullptr && layerNode->isArray()) {
        for (const auto& entry : layerNode->array()) {
            if (!entry.isObject()) continue;
            LevelLayer layer;
            if (const auto* id = entry.get("id"); id != nullptr && id->isNumber())
                layer.id = static_cast<std::uint64_t>(id->number());
            (void)core::json::asString(entry.get("name"), layer.name);
            if (const auto* v = entry.get("visible"); v != nullptr && v->isBool()) layer.visible = v->boolean();
            if (const auto* v = entry.get("frozen"); v != nullptr && v->isBool()) layer.frozen = v->boolean();
            document.layers.push_back(std::move(layer));
        }
    }
    if (const auto* render2d = root.get("renderSettings2D"); render2d != nullptr && render2d->isObject()) {
        auto& rs = document.renderSettings2D;
        if (const auto* ppu = render2d->get("pixelsPerUnit"); ppu != nullptr && ppu->isNumber())
            rs.pixelsPerUnit = static_cast<std::uint32_t>(ppu->number());
        if (const auto* cw = render2d->get("cameraWidth"); cw != nullptr && cw->isNumber())
            rs.cameraWidth = static_cast<float>(cw->number());
        if (const auto* ch = render2d->get("cameraHeight"); ch != nullptr && ch->isNumber())
            rs.cameraHeight = static_cast<float>(ch->number());
        const auto ambient = intArray(render2d->get("ambient"), 3);
        if (ambient.size() == 3) { rs.ambientR = ambient[0]; rs.ambientG = ambient[1]; rs.ambientB = ambient[2]; }
        if (const auto* ys = render2d->get("ySortGlobal"); ys != nullptr && ys->isBool())
            rs.ySortGlobal = ys->boolean();
    }
    if (const auto* subNode = root.get("subLevels"); subNode != nullptr && subNode->isArray()) {
        for (const auto& entry : subNode->array()) {
            if (!entry.isObject()) continue;
            SubLevelRef sub;
            (void)core::json::asString(entry.get("path"), sub.path);
            if (const auto* e = entry.get("enabled"); e != nullptr && e->isBool()) sub.enabled = e->boolean();
            const auto offset = numberArray(entry.get("offset"), 3);
            if (offset.size() == 3) sub.offset = {offset[0], offset[1], offset[2]};
            document.subLevels.push_back(std::move(sub));
        }
    }
    if (const auto* eventNode = root.get("events")) {
        if (!events::LevelEventSystem::fromJson(*eventNode, document.events, error)) return false;
    }
    out = std::move(document);
    return true;
}

std::string serializeELevel(const LevelDocument& document) {
    std::ostringstream out;
    // max_digits10 keeps every float exactly round-trippable (default 6 digits
    // silently corrupted large coordinates).
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "{\n";
    out << "  \"format\": \"irrcry.elevel\",\n";
    out << "  \"version\": 1,\n";
    out << "  \"levelGuid\": " << quoted(document.levelGuid.toString()) << ",\n";
    out << "  \"name\": " << quoted(document.name) << ",\n";
    out << "  \"mode\": " << quoted(toString(document.mode)) << ",\n";
    out << "  \"sectorSize\": " << document.sectorSize << ",\n";
    const auto& env = document.environment;
    out << "  \"environment\": { \"timeOfDay\": " << env.timeOfDay
        << ", \"fogStart\": " << env.fogStart << ", \"fogEnd\": " << env.fogEnd
        << ", \"fogDensity\": " << env.fogDensity << ", \"fogEnabled\": " << (env.fogEnabled ? "true" : "false")
        << ", \"fogR\": " << env.fogR << ", \"fogG\": " << env.fogG << ", \"fogB\": " << env.fogB
        << ", \"wind\": [" << env.wind.x << ", " << env.wind.y << ", " << env.wind.z << "] },\n";
    out << "  \"terrain\": { \"visible\": " << (document.terrain.visible ? "true" : "false")
        << ", \"heightData\": " << quoted(document.terrain.heightData)
        << ", \"paintData\": " << quoted(document.terrain.paintData) << " },\n";
    out << "  \"layers\": [";
    for (std::size_t i = 0; i < document.layers.size(); ++i) {
        const auto& layer = document.layers[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    { \"id\": " << layer.id << ", \"name\": " << quoted(layer.name)
            << ", \"visible\": " << (layer.visible ? "true" : "false")
            << ", \"frozen\": " << (layer.frozen ? "true" : "false") << " }";
    }
    out << (document.layers.empty() ? "]" : "\n  ]") << ",\n";
    {
        const auto& rs = document.renderSettings2D;
        out << "  \"renderSettings2D\": { \"pixelsPerUnit\": " << rs.pixelsPerUnit
            << ", \"cameraWidth\": " << rs.cameraWidth
            << ", \"cameraHeight\": " << rs.cameraHeight
            << ", \"ambient\": [" << rs.ambientR << ", " << rs.ambientG << ", " << rs.ambientB << "]"
            << ", \"ySortGlobal\": " << (rs.ySortGlobal ? "true" : "false") << " },\n";
    }
    out << "  \"subLevels\": [";
    for (std::size_t i = 0; i < document.subLevels.size(); ++i) {
        const auto& sub = document.subLevels[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    { \"path\": " << quoted(sub.path)
            << ", \"enabled\": " << (sub.enabled ? "true" : "false") << ", \"offset\": ["
            << sub.offset.x << ", " << sub.offset.y << ", " << sub.offset.z << "] }";
    }
    out << (document.subLevels.empty() ? "]" : "\n  ]") << ",\n";
    out << "  \"entities\": [";
    for (std::size_t i = 0; i < document.entities.size(); ++i) {
        const auto& entity = document.entities[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "  {\n";
        out << "    \"id\": " << entity.id << ", \"name\": " << quoted(entity.name)
            << ", \"kind\": " << entity.kind << ", \"layerId\": " << entity.layerId << ",\n";
        out << "    \"transform\": {\n";
        appendVec3(out, "position", entity.transform.position); out << ",\n";
        appendVec3(out, "rotationEulerDeg", entity.transform.rotationEulerDeg); out << ",\n";
        appendVec3(out, "scale", entity.transform.scale); out << "\n";
        out << "    },\n";
        out << "    \"visible\": " << (entity.visible ? "true" : "false")
            << ", \"parentId\": " << entity.parentId
            << ", \"assetPath\": " << quoted(entity.assetPath)
            << ", \"sortingLayer\": " << quoted(entity.sortingLayer)
            << ", \"orderInLayer\": " << entity.orderInLayer
            << ", \"ySort\": " << (entity.ySort ? "true" : "false") << ",\n";
        if (!entity.material) {
            out << "    \"material\": null,\n";
        } else {
            const auto& m = *entity.material;
            out << "    \"material\": { \"textureLayers\": ["
                << quoted(m.textureLayers[0]) << ", " << quoted(m.textureLayers[1]) << ", "
                << quoted(m.textureLayers[2]) << ", " << quoted(m.textureLayers[3]) << "]"
                << ", \"diffuse\": [" << m.diffuseR << ", " << m.diffuseG << ", " << m.diffuseB << ", " << m.diffuseA << "]"
                << ", \"ambient\": [" << m.ambientR << ", " << m.ambientG << ", " << m.ambientB << "]"
                << ", \"specular\": [" << m.specularR << ", " << m.specularG << ", " << m.specularB << "]"
                << ", \"emissive\": [" << m.emissiveR << ", " << m.emissiveG << ", " << m.emissiveB << "]"
                << ", \"shininess\": " << m.shininess
                << ", \"wireframe\": " << (m.wireframe ? "true" : "false")
                << ", \"lighting\": " << (m.lighting ? "true" : "false")
                << ", \"backfaceCulling\": " << (m.backfaceCulling ? "true" : "false")
                << ", \"transparent\": " << (m.transparent ? "true" : "false") << " },\n";
        }
        out << "    \"strideHint\": " << static_cast<unsigned>(entity.strideHint) << ",\n";
        out << "    \"components\": [";
        for (std::size_t j = 0; j < entity.components.size(); ++j) {
            const auto& component = entity.components[j];
            out << (j == 0 ? "\n" : ",\n");
            out << "      { \"kind\": " << static_cast<unsigned>(component.componentKind)
                << ", \"enabled\": " << (component.enabled ? "true" : "false") << ", \"params\": {";
            for (std::size_t k = 0; k < component.params.size(); ++k) {
                out << (k == 0 ? "\n" : ",\n") << "        " << quoted(component.params[k].first) << ": ";
                serializeComponentParam(out, component.params[k].second);
            }
            out << (component.params.empty() ? "}" : "\n      }") << " }";
        }
        out << (entity.components.empty() ? "]" : "\n    ]") << ",\n";
        if (entity.script.classGuid.isZero()) {
            out << "    \"script\": null,\n";
        } else {
            serializeScriptComponent(out, entity.script);
        }
        if (entity.prefabGuid.isZero()) {
            out << "    \"prefab\": null\n";
        } else {
            out << "    \"prefab\": { \"guid\": " << quoted(entity.prefabGuid.toString())
                << ", \"parentId\": " << entity.prefabParentId << ", \"overrides\": {";
            for (std::size_t j = 0; j < entity.prefabOverrides.size(); ++j) {
                out << (j == 0 ? "\n" : ",\n") << "      " << quoted(entity.prefabOverrides[j].first) << ": "
                    << scripting::serializeValue(entity.prefabOverrides[j].second);
            }
            out << (entity.prefabOverrides.empty() ? "}" : "\n    }") << " }\n";
        }
        out << "  }";
    }
    out << (document.entities.empty() ? "]" : "\n  ]") << ",\n";
    out << "  \"events\": " << core::json::dump(events::LevelEventSystem::toJson(document.events), 2) << ",\n";
    out << "  \"tilemaps\": [";
    for (std::size_t i = 0; i < document.tilemaps.size(); ++i) {
        const auto& tilemap = document.tilemaps[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "  { \"name\": " << quoted(tilemap.name) << ", \"cellSizePx\": " << tilemap.cellSizePx
            << ", \"width\": " << tilemap.width << ", \"height\": " << tilemap.height << ", \"cells\": [\n";
        for (std::size_t y = 0; y < tilemap.cells.size(); ++y) {
            const auto& cell = tilemap.cells[y];
            out << "    { \"tileId\": " << cell.tileId << ", \"bitmask\": " << static_cast<unsigned>(cell.bitmask)
                << ", \"flags\": " << static_cast<unsigned>(cell.flags) << " }" << (y + 1 < tilemap.cells.size() ? "," : "") << "\n";
        }
        out << "  ] }";
    }
    out << (document.tilemaps.empty() ? "]" : "\n  ]") << "\n";
    out << "}\n";
    return out.str();
}

bool loadELevel(const std::filesystem::path& file, LevelDocument& out,
                const scripting::ScriptBindingRegistry* registry, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = "cannot open .elevel file: " + core::pathToUtf8(file);
        return false;
    }
    std::string json{std::istreambuf_iterator<char>(in), {}};
    return parseELevel(json, out, registry, error);
}

bool saveELevel(const std::filesystem::path& file, const LevelDocument& document, std::string* error) {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out) {
        if (error) *error = "cannot write .elevel file: " + core::pathToUtf8(file);
        return false;
    }
    const auto text = serializeELevel(document);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    return out.good();
}

} // namespace irrcry::level
