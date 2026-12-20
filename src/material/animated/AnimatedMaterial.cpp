#include "material/animated/AnimatedMaterial.h"

#include "core/Json.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <limits>
#include <set>
#include <sstream>

namespace irrcry::material::animated {
namespace {
float sampleTrack(const Track& track, float time) {
    if (track.keys.empty()) return 0.0f;
    time = std::isfinite(time) ? time : 0.0f;
    const auto hi = std::upper_bound(track.keys.begin(), track.keys.end(), time,
        [](float t, const Key& key) { return t < key.time; });
    if (hi == track.keys.begin()) return hi->value;
    if (hi == track.keys.end()) return track.keys.back().value;
    const auto lo = hi - 1;
    const float span = hi->time - lo->time;
    const float alpha = span > 1e-7f ? std::clamp((time - lo->time) / span, 0.0f, 1.0f) : 0.0f;
    return lo->value + (hi->value - lo->value) * alpha;
}

std::string sanitizeIdentifier(const std::string& name) {
    std::string result;
    result.reserve(name.size() + 16);
    for (const unsigned char ch : name) {
        if (std::isalnum(ch) || ch == '_') result.push_back(static_cast<char>(ch));
        else result.push_back('_');
    }
    if (result.empty() || std::isdigit(static_cast<unsigned char>(result.front())))
        result.insert(result.begin(), '_');
    return result;
}

} // namespace

bool Definition::validate(std::string* error) const {
    const auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (version != 1) return fail("unsupported animated material version");
    if (flipbookColumns < 1 || flipbookRows < 1 || flipbookColumns > 4096 || flipbookRows > 4096)
        return fail("flipbook grid is outside the supported range");
    if (!std::isfinite(flipbookFps) || flipbookFps < 0.0f ||
        !std::isfinite(uvPanX) || !std::isfinite(uvPanY) ||
        !std::isfinite(uvRotationDeg) || !std::isfinite(uvDistortion))
        return fail("animated material values must be finite and flipbook FPS non-negative");
    const std::uint64_t frameCount = std::uint64_t(flipbookColumns) * std::uint64_t(flipbookRows);
    if (frameCount > 16'777'216ull) return fail("flipbook contains too many cells");

    std::set<std::string> names;
    std::set<std::string> uniforms;
    for (const auto& track : tracks) {
        if (track.name.empty() || track.keys.empty()) return fail("parameter track requires a name and at least one key");
        if (static_cast<unsigned>(track.type) > static_cast<unsigned>(TrackType::Dissolve))
            return fail("parameter track has an unknown type");
        if (!names.insert(track.name).second) return fail("parameter track names must be unique");
        if (!uniforms.insert(uniformName(track)).second) return fail("parameter tracks map to a duplicate GLSL uniform");
        float previous = -std::numeric_limits<float>::infinity();
        for (const auto& key : track.keys) {
            if (!std::isfinite(key.time) || !std::isfinite(key.value) || key.time <= previous)
                return fail("track key times must be finite and strictly increasing; values must be finite");
            previous = key.time;
        }
    }
    return true;
}

std::unordered_map<std::string, float> Definition::evaluate(float time) const {
    std::unordered_map<std::string, float> result;
    result.reserve(tracks.size());
    for (const auto& track : tracks) result[track.name] = sampleTrack(track, time);
    return result;
}

Evaluation Definition::evaluateFrame(float time) const {
    Evaluation result;
    time = std::isfinite(time) ? std::max(0.0f, time) : 0.0f;
    result.uvOffsetX = uvPanX * time;
    result.uvOffsetY = uvPanY * time;
    result.uvRotationDeg = uvRotationDeg * time;
    result.uvDistortion = uvDistortion;
    result.parameters = evaluate(time);

    const std::int64_t totalFrames = std::int64_t(flipbookColumns) * flipbookRows;
    if (totalFrames <= 1 || flipbookFps <= 0.0f) return result;
    const double rawFrame = std::floor(static_cast<double>(time) * flipbookFps);
    std::int64_t frame = static_cast<std::int64_t>(std::min(rawFrame, static_cast<double>(std::numeric_limits<std::int64_t>::max())));
    if (flipbookLoop) frame %= totalFrames;
    else frame = std::clamp<std::int64_t>(frame, 0, totalFrames - 1);
    result.flipbookFrame = static_cast<int>(frame);
    result.flipbookColumn = result.flipbookFrame % flipbookColumns;
    result.flipbookRow = result.flipbookFrame / flipbookColumns;
    const float cellW = 1.0f / static_cast<float>(flipbookColumns);
    const float cellH = 1.0f / static_cast<float>(flipbookRows);
    result.flipbookUv = {result.flipbookColumn * cellW, result.flipbookRow * cellH,
                         (result.flipbookColumn + 1) * cellW, (result.flipbookRow + 1) * cellH};
    return result;
}

std::string Definition::uniformName(const Track& track) const {
    return "u_irrcry_track_" + sanitizeIdentifier(track.name);
}

std::string Definition::toJson() const {
    using namespace core::json;
    Value root = Value::Object{};
    root["version"] = static_cast<int>(version);
    root["flipbookColumns"] = flipbookColumns;
    root["flipbookRows"] = flipbookRows;
    root["flipbookFps"] = flipbookFps;
    root["flipbookLoop"] = flipbookLoop;
    root["uvPanX"] = uvPanX;
    root["uvPanY"] = uvPanY;
    root["uvRotationDeg"] = uvRotationDeg;
    root["uvDistortion"] = uvDistortion;
    Value::Array trackArray;
    for (const auto& track : tracks) {
        Value item = Value::Object{};
        item["name"] = track.name;
        item["type"] = static_cast<int>(track.type);
        Value::Array keys;
        for (const auto& key : track.keys) keys.emplace_back(Value::Array{key.time, key.value});
        item["keys"] = std::move(keys);
        trackArray.push_back(std::move(item));
    }
    root["tracks"] = std::move(trackArray);
    return dump(root);
}

bool Definition::fromJson(const std::string& json, Definition& output, std::string* error) {
    try {
        using namespace core::json;
        const auto root = Parser(json).parse();
        if (!root.isObject()) throw ParseError("root object required", 0);
        Definition definition;
        const auto number = [&](const char* key, float& value) {
            if (const auto* item = root.get(key); item && item->isNumber()) value = static_cast<float>(item->number());
        };
        const auto integer = [&](const char* key, int& value) {
            if (const auto* item = root.get(key); item && item->isNumber()) value = static_cast<int>(item->number());
        };
        int serializedVersion = static_cast<int>(definition.version);
        integer("version", serializedVersion);
        if (serializedVersion < 0) throw ParseError("negative animated material version", 0);
        definition.version = static_cast<std::uint32_t>(serializedVersion);
        integer("flipbookColumns", definition.flipbookColumns);
        integer("flipbookRows", definition.flipbookRows);
        number("flipbookFps", definition.flipbookFps);
        number("uvPanX", definition.uvPanX);
        number("uvPanY", definition.uvPanY);
        number("uvRotationDeg", definition.uvRotationDeg);
        number("uvDistortion", definition.uvDistortion);
        if (const auto* item = root.get("flipbookLoop"); item && item->isBool()) definition.flipbookLoop = item->boolean();
        if (const auto* array = root.get("tracks"); array && array->isArray()) {
            for (const auto& value : array->array()) {
                if (!value.isObject()) throw ParseError("track must be an object", 0);
                Track track;
                if (!asString(value.get("name"), track.name)) throw ParseError("track name missing", 0);
                if (const auto* type = value.get("type"); type && type->isNumber()) {
                    const int raw = static_cast<int>(type->number());
                    if (raw < 0 || raw > 3) throw ParseError("unknown track type", 0);
                    track.type = static_cast<TrackType>(raw);
                }
                const auto* keys = value.get("keys");
                if (!keys || !keys->isArray()) throw ParseError("track keys array missing", 0);
                for (const auto& pair : keys->array()) {
                    if (!pair.isArray() || pair.array().size() != 2 ||
                        !pair.array()[0].isNumber() || !pair.array()[1].isNumber())
                        throw ParseError("track key must contain time and value", 0);
                    track.keys.push_back({static_cast<float>(pair.array()[0].number()),
                                          static_cast<float>(pair.array()[1].number())});
                }
                definition.tracks.push_back(std::move(track));
            }
        }
        std::string why;
        if (!definition.validate(&why)) throw ParseError(why, 0);
        output = std::move(definition);
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

std::string Definition::glsl330() const {
    std::ostringstream shader;
    shader << R"GLSL(#version 330 core
uniform float u_anim_time;
uniform vec2 u_anim_uv_pan_per_second;
uniform float u_anim_uv_rotation_degrees_per_second;
uniform float u_anim_uv_distortion;
uniform vec2 u_anim_flipbook_grid;
uniform float u_anim_flipbook_fps;
uniform float u_anim_flipbook_loop;

vec2 irrcry_animated_uv(vec2 uv) {
    float angle = radians(u_anim_uv_rotation_degrees_per_second * u_anim_time);
    mat2 rotation = mat2(cos(angle), -sin(angle), sin(angle), cos(angle));
    vec2 wobble = vec2(sin((uv.y + u_anim_time) * 6.2831853),
                       cos((uv.x - u_anim_time) * 6.2831853));
    return rotation * (uv + u_anim_uv_pan_per_second * u_anim_time) +
           wobble * u_anim_uv_distortion;
}

vec2 irrcry_flipbook_uv(vec2 uv) {
    vec2 grid = max(u_anim_flipbook_grid, vec2(1.0));
    float frameCount = grid.x * grid.y;
    float frame = floor(max(0.0, u_anim_time) * max(0.0, u_anim_flipbook_fps));
    frame = u_anim_flipbook_loop > 0.5 ? mod(frame, frameCount) : min(frame, frameCount - 1.0);
    vec2 cell = vec2(mod(frame, grid.x), floor(frame / grid.x));
    return (uv + cell) / grid;
}
)GLSL";
    std::set<std::string> emitted;
    for (const auto& track : tracks) {
        const auto uniform = uniformName(track);
        if (emitted.insert(uniform).second)
            shader << "uniform float " << uniform << "; // " << track.name << "\n";
    }
    return shader.str();
}

} // namespace irrcry::material::animated
