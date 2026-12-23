#include "engine/EnvironmentPreset.h"
#include "core/Json.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <system_error>

namespace irrcry::engine {
namespace {
constexpr float kDayHours = 24.0f;
constexpr float kEpsilon = 1.0e-5f;

float finiteOr(float v, float fallback = 0.0f) noexcept {
    return std::isfinite(v) ? v : fallback;
}
float wrapHour(float hour) noexcept {
    if (!std::isfinite(hour)) return 0.0f;
    float wrapped = std::fmod(hour, kDayHours);
    if (wrapped < 0.0f) wrapped += kDayHours;
    return wrapped;
}
float clampProperty(EnvironmentProperty p, float value) noexcept {
    value = finiteOr(value, environmentValue(EnvironmentSettings{}, p));
    switch (p) {
        case EnvironmentProperty::FogStart: return std::clamp(value, 0.0f, 100000.0f);
        case EnvironmentProperty::FogEnd: return std::clamp(value, 0.01f, 100000.0f);
        case EnvironmentProperty::FogDensity: return std::clamp(value, 0.0f, 1.0f);
        case EnvironmentProperty::FogRed:
        case EnvironmentProperty::FogGreen:
        case EnvironmentProperty::FogBlue: return std::clamp(value, 0.0f, 255.0f);
        case EnvironmentProperty::WindX:
        case EnvironmentProperty::WindY:
        case EnvironmentProperty::WindZ: return std::clamp(value, -10000.0f, 10000.0f);
    }
    return value;
}
float hermite(float p0, float p1, float m0, float m1, float t, float duration) noexcept {
    const float t2 = t * t, t3 = t2 * t;
    return (2.0f*t3 - 3.0f*t2 + 1.0f)*p0 + (t3 - 2.0f*t2 + t)*m0*duration
         + (-2.0f*t3 + 3.0f*t2)*p1 + (t3 - t2)*m1*duration;
}
const core::json::Value* member(const core::json::Value& v, const char* key) {
    return v.get(key);
}
bool readNumber(const core::json::Value& v, const char* key, float& out) {
    const auto* p = member(v, key);
    if (!p || !p->isNumber() || !std::isfinite(p->number())) return false;
    out = static_cast<float>(p->number());
    return true;
}
bool readBool(const core::json::Value& v, const char* key, bool& out) {
    const auto* p = member(v, key);
    if (!p || !p->isBool()) return false;
    out = p->boolean();
    return true;
}
bool readString(const core::json::Value& v, const char* key, std::string& out) {
    const auto* p = member(v, key);
    if (!p || !p->isString()) return false;
    out = p->string();
    return true;
}
core::json::Value makeNumber(float value) { return core::json::Value(static_cast<double>(value)); }

core::json::Value settingsToJson(const EnvironmentSettings& s) {
    core::json::Value::Object o;
    o.emplace("timeOfDay", makeNumber(s.timeOfDay));
    o.emplace("fogStart", makeNumber(s.fogStart));
    o.emplace("fogEnd", makeNumber(s.fogEnd));
    o.emplace("fogDensity", makeNumber(s.fogDensity));
    o.emplace("fogEnabled", core::json::Value(s.fogEnabled));
    o.emplace("fogR", core::json::Value(s.fogR));
    o.emplace("fogG", core::json::Value(s.fogG));
    o.emplace("fogB", core::json::Value(s.fogB));
    o.emplace("windX", makeNumber(s.wind.x));
    o.emplace("windY", makeNumber(s.wind.y));
    o.emplace("windZ", makeNumber(s.wind.z));
    return o;
}
bool settingsFromJson(const core::json::Value& v, EnvironmentSettings& s) {
    if (!v.isObject()) return false;
    (void)readNumber(v, "timeOfDay", s.timeOfDay);
    (void)readNumber(v, "fogStart", s.fogStart);
    (void)readNumber(v, "fogEnd", s.fogEnd);
    (void)readNumber(v, "fogDensity", s.fogDensity);
    (void)readBool(v, "fogEnabled", s.fogEnabled);
    float color{};
    if (readNumber(v, "fogR", color)) s.fogR = static_cast<int>(std::lround(color));
    if (readNumber(v, "fogG", color)) s.fogG = static_cast<int>(std::lround(color));
    if (readNumber(v, "fogB", color)) s.fogB = static_cast<int>(std::lround(color));
    (void)readNumber(v, "windX", s.wind.x);
    (void)readNumber(v, "windY", s.wind.y);
    (void)readNumber(v, "windZ", s.wind.z);
    s.timeOfDay = wrapHour(s.timeOfDay);
    s.fogStart = clampProperty(EnvironmentProperty::FogStart, s.fogStart);
    s.fogEnd = std::max(s.fogStart + 0.01f, clampProperty(EnvironmentProperty::FogEnd, s.fogEnd));
    s.fogDensity = clampProperty(EnvironmentProperty::FogDensity, s.fogDensity);
    s.fogR = static_cast<int>(clampProperty(EnvironmentProperty::FogRed, static_cast<float>(s.fogR)));
    s.fogG = static_cast<int>(clampProperty(EnvironmentProperty::FogGreen, static_cast<float>(s.fogG)));
    s.fogB = static_cast<int>(clampProperty(EnvironmentProperty::FogBlue, static_cast<float>(s.fogB)));
    s.wind.x = clampProperty(EnvironmentProperty::WindX, s.wind.x);
    s.wind.y = clampProperty(EnvironmentProperty::WindY, s.wind.y);
    s.wind.z = clampProperty(EnvironmentProperty::WindZ, s.wind.z);
    return true;
}
} // namespace

const char* toString(EnvironmentProperty p) noexcept {
    switch (p) {
        case EnvironmentProperty::FogStart: return "FogStart";
        case EnvironmentProperty::FogEnd: return "FogEnd";
        case EnvironmentProperty::FogDensity: return "FogDensity";
        case EnvironmentProperty::FogRed: return "FogRed";
        case EnvironmentProperty::FogGreen: return "FogGreen";
        case EnvironmentProperty::FogBlue: return "FogBlue";
        case EnvironmentProperty::WindX: return "WindX";
        case EnvironmentProperty::WindY: return "WindY";
        case EnvironmentProperty::WindZ: return "WindZ";
    }
    return "FogDensity";
}
bool environmentPropertyFromString(const std::string& s, EnvironmentProperty& out) noexcept {
    for (auto p : {EnvironmentProperty::FogStart, EnvironmentProperty::FogEnd,
                   EnvironmentProperty::FogDensity, EnvironmentProperty::FogRed,
                   EnvironmentProperty::FogGreen, EnvironmentProperty::FogBlue,
                   EnvironmentProperty::WindX, EnvironmentProperty::WindY,
                   EnvironmentProperty::WindZ}) {
        if (s == toString(p)) { out = p; return true; }
    }
    return false;
}
const char* toString(EnvironmentInterpolation i) noexcept {
    switch (i) {
        case EnvironmentInterpolation::Step: return "step";
        case EnvironmentInterpolation::Linear: return "linear";
        case EnvironmentInterpolation::Smooth: return "smooth";
        case EnvironmentInterpolation::CubicHermite: return "cubic";
    }
    return "smooth";
}
bool environmentInterpolationFromString(const std::string& s, EnvironmentInterpolation& out) noexcept {
    if (s == "step") out = EnvironmentInterpolation::Step;
    else if (s == "linear") out = EnvironmentInterpolation::Linear;
    else if (s == "smooth") out = EnvironmentInterpolation::Smooth;
    else if (s == "cubic") out = EnvironmentInterpolation::CubicHermite;
    else return false;
    return true;
}
float environmentValue(const EnvironmentSettings& s, EnvironmentProperty p) noexcept {
    switch (p) {
        case EnvironmentProperty::FogStart: return s.fogStart;
        case EnvironmentProperty::FogEnd: return s.fogEnd;
        case EnvironmentProperty::FogDensity: return s.fogDensity;
        case EnvironmentProperty::FogRed: return static_cast<float>(s.fogR);
        case EnvironmentProperty::FogGreen: return static_cast<float>(s.fogG);
        case EnvironmentProperty::FogBlue: return static_cast<float>(s.fogB);
        case EnvironmentProperty::WindX: return s.wind.x;
        case EnvironmentProperty::WindY: return s.wind.y;
        case EnvironmentProperty::WindZ: return s.wind.z;
    }
    return 0.0f;
}
void setEnvironmentValue(EnvironmentSettings& s, EnvironmentProperty p, float value) noexcept {
    value = clampProperty(p, value);
    switch (p) {
        case EnvironmentProperty::FogStart: s.fogStart = value; break;
        case EnvironmentProperty::FogEnd: s.fogEnd = value; break;
        case EnvironmentProperty::FogDensity: s.fogDensity = value; break;
        case EnvironmentProperty::FogRed: s.fogR = static_cast<int>(std::lround(value)); break;
        case EnvironmentProperty::FogGreen: s.fogG = static_cast<int>(std::lround(value)); break;
        case EnvironmentProperty::FogBlue: s.fogB = static_cast<int>(std::lround(value)); break;
        case EnvironmentProperty::WindX: s.wind.x = value; break;
        case EnvironmentProperty::WindY: s.wind.y = value; break;
        case EnvironmentProperty::WindZ: s.wind.z = value; break;
    }
    if (s.fogEnd <= s.fogStart) s.fogEnd = s.fogStart + 0.01f;
}

bool EnvironmentCurve::upsert(EnvironmentKeyframe key) {
    if (!std::isfinite(key.hour) || !std::isfinite(key.value) ||
        !std::isfinite(key.tangentIn) || !std::isfinite(key.tangentOut)) return false;
    key.hour = wrapHour(key.hour);
    key.value = clampProperty(property, key.value);
    auto it = std::lower_bound(keys.begin(), keys.end(), key.hour,
        [](const EnvironmentKeyframe& existing, float hour) { return existing.hour < hour; });
    if (it != keys.end() && std::abs(it->hour - key.hour) <= kEpsilon) *it = key;
    else if (it != keys.begin() && std::abs((it - 1)->hour - key.hour) <= kEpsilon) *(it - 1) = key;
    else keys.insert(it, key);
    return true;
}
bool EnvironmentCurve::eraseAt(std::size_t index) {
    if (index >= keys.size()) return false;
    keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}
float EnvironmentCurve::evaluate(float hour, float fallback) const noexcept {
    if (keys.empty()) return fallback;
    if (keys.size() == 1) return keys.front().value;
    const float t = wrapHour(hour);
    auto rightIt = std::upper_bound(keys.begin(), keys.end(), t,
        [](float h, const EnvironmentKeyframe& k) { return h < k.hour; });
    const EnvironmentKeyframe* left{};
    const EnvironmentKeyframe* right{};
    float leftHour{}, rightHour{}, sampleHour = t;
    if (rightIt == keys.begin()) {
        left = &keys.back(); right = &keys.front();
        leftHour = left->hour - kDayHours; rightHour = right->hour;
        if (sampleHour > rightHour) sampleHour -= kDayHours;
    } else if (rightIt == keys.end()) {
        left = &keys.back(); right = &keys.front();
        leftHour = left->hour; rightHour = right->hour + kDayHours;
    } else {
        left = &*(rightIt - 1); right = &*rightIt;
        leftHour = left->hour; rightHour = right->hour;
    }
    const float duration = rightHour - leftHour;
    if (duration <= kEpsilon) return right->value;
    const float alpha = std::clamp((sampleHour - leftHour) / duration, 0.0f, 1.0f);
    switch (left->interpolation) {
        case EnvironmentInterpolation::Step: return left->value;
        case EnvironmentInterpolation::Linear:
            return left->value + (right->value - left->value) * alpha;
        case EnvironmentInterpolation::Smooth: {
            const float smooth = alpha * alpha * (3.0f - 2.0f * alpha);
            return left->value + (right->value - left->value) * smooth;
        }
        case EnvironmentInterpolation::CubicHermite:
            return clampProperty(property, hermite(left->value, right->value,
                left->tangentOut, right->tangentIn, alpha, duration));
    }
    return fallback;
}

EnvironmentSettings EnvironmentPreset::evaluate(float hour) const noexcept {
    EnvironmentSettings result = settings;
    result.timeOfDay = wrapHour(hour);
    for (const auto& curve : curves)
        setEnvironmentValue(result, curve.property,
            curve.evaluate(result.timeOfDay, environmentValue(result, curve.property)));
    return result;
}
EnvironmentCurve* EnvironmentPreset::findCurve(EnvironmentProperty p) noexcept {
    auto it = std::find_if(curves.begin(), curves.end(), [p](const auto& c) { return c.property == p; });
    return it == curves.end() ? nullptr : &*it;
}
const EnvironmentCurve* EnvironmentPreset::findCurve(EnvironmentProperty p) const noexcept {
    auto it = std::find_if(curves.begin(), curves.end(), [p](const auto& c) { return c.property == p; });
    return it == curves.end() ? nullptr : &*it;
}
EnvironmentCurve& EnvironmentPreset::ensureCurve(EnvironmentProperty p) {
    if (auto* existing = findCurve(p)) return *existing;
    if (curves.size() >= MaxCurves) throw std::length_error("environment preset curve limit exceeded");
    curves.push_back(EnvironmentCurve{p, {}});
    return curves.back();
}

std::string EnvironmentPreset::toJson() const {
    core::json::Value::Object root;
    root.emplace("format", "IrrCryEnvironmentPreset");
    root.emplace("version", static_cast<int>(FormatVersion));
    root.emplace("name", name);
    root.emplace("settings", settingsToJson(settings));
    core::json::Value::Array curveArray;
    for (const auto& curve : curves) {
        core::json::Value::Object c;
        c.emplace("property", toString(curve.property));
        core::json::Value::Array keysArray;
        for (const auto& key : curve.keys) {
            core::json::Value::Object k;
            k.emplace("hour", makeNumber(key.hour));
            k.emplace("value", makeNumber(key.value));
            k.emplace("interpolation", toString(key.interpolation));
            k.emplace("tangentIn", makeNumber(key.tangentIn));
            k.emplace("tangentOut", makeNumber(key.tangentOut));
            keysArray.emplace_back(std::move(k));
        }
        c.emplace("keys", std::move(keysArray));
        curveArray.emplace_back(std::move(c));
    }
    root.emplace("curves", std::move(curveArray));
    return core::json::dump(root, 2);
}
bool EnvironmentPreset::fromJson(const std::string& text, EnvironmentPreset& output, std::string* error) {
    auto fail = [&](const char* message) { if (error) *error = message; return false; };
    if (text.empty() || text.size() > MaxFileBytes) return fail("environment preset is empty or exceeds 8 MiB");
    try {
        const auto root = core::json::Parser(text).parse();
        if (!root.isObject()) return fail("environment preset root must be an object");
        std::string format;
        if (!readString(root, "format", format) || format != "IrrCryEnvironmentPreset") return fail("invalid environment preset format identifier");
        const auto* version = member(root, "version");
        if (!version || !version->isNumber() || version->number() != static_cast<double>(FormatVersion)) return fail("unsupported environment preset version");
        EnvironmentPreset candidate;
        if (!readString(root, "name", candidate.name) || candidate.name.empty() || candidate.name.size() > 256) return fail("environment preset name is missing or invalid");
        const auto* settings = member(root, "settings");
        if (!settings || !settingsFromJson(*settings, candidate.settings)) return fail("environment settings object is missing or invalid");
        const auto* curves = member(root, "curves");
        if (!curves || !curves->isArray() || curves->array().size() > MaxCurves) return fail("environment curves array is missing or exceeds the curve limit");
        for (const auto& sourceCurve : curves->array()) {
            if (!sourceCurve.isObject()) return fail("curve entry must be an object");
            std::string propertyName;
            if (!readString(sourceCurve, "property", propertyName)) return fail("curve property is missing");
            EnvironmentProperty property{};
            if (!environmentPropertyFromString(propertyName, property) || candidate.findCurve(property)) return fail("curve property is invalid or duplicated");
            const auto* sourceKeys = member(sourceCurve, "keys");
            if (!sourceKeys || !sourceKeys->isArray() || sourceKeys->array().size() > MaxKeysPerCurve) return fail("curve keys are missing or exceed the key limit");
            EnvironmentCurve curve; curve.property = property;
            for (const auto& sourceKey : sourceKeys->array()) {
                EnvironmentKeyframe key;
                std::string interpolation;
                if (!readNumber(sourceKey, "hour", key.hour) || !readNumber(sourceKey, "value", key.value) ||
                    !readString(sourceKey, "interpolation", interpolation) ||
                    !environmentInterpolationFromString(interpolation, key.interpolation)) return fail("keyframe has missing or invalid fields");
                (void)readNumber(sourceKey, "tangentIn", key.tangentIn);
                (void)readNumber(sourceKey, "tangentOut", key.tangentOut);
                if (curve.keys.size() >= MaxKeysPerCurve || !curve.upsert(key)) return fail("invalid or excessive keyframes");
            }
            candidate.curves.push_back(std::move(curve));
        }
        output = std::move(candidate);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        if (error) *error = std::string("environment preset parse error: ") + e.what();
        return false;
    }
}
bool EnvironmentPreset::saveToFile(const std::filesystem::path& path, const EnvironmentPreset& preset, std::string* error) {
    if (path.empty()) { if (error) *error = "environment preset path is empty"; return false; }
    auto temp = path;
    temp += ".tmp";
    try {
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
        const std::string data = preset.toJson();
        if (data.size() > MaxFileBytes) { if (error) *error = "environment preset exceeds 8 MiB"; return false; }
        { std::ofstream out(temp, std::ios::binary | std::ios::trunc);
          if (!out) { if (error) *error = "cannot create temporary environment preset"; return false; }
          out.write(data.data(), static_cast<std::streamsize>(data.size()));
          out.flush();
          if (!out.good()) { if (error) *error = "failed writing environment preset"; return false; } }
        std::error_code ec;
        std::filesystem::rename(temp, path, ec);
        if (ec && std::filesystem::exists(path)) {
            // Windows cannot rename over an existing destination. Move the old
            // preset aside first and restore it if installing the new file fails.
            auto backup = path;
            backup += ".bak";
            std::error_code backupError;
            std::filesystem::remove(backup, backupError);
            backupError.clear();
            std::filesystem::rename(path, backup, backupError);
            if (!backupError) {
                ec.clear();
                std::filesystem::rename(temp, path, ec);
                if (ec) {
                    std::error_code restoreError;
                    std::filesystem::rename(backup, path, restoreError);
                } else {
                    std::filesystem::remove(backup, backupError);
                }
            } else {
                ec = backupError;
            }
        }
        if (ec) { if (error) *error = "cannot replace environment preset: " + ec.message(); return false; }
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        std::error_code ignored; std::filesystem::remove(temp, ignored);
        if (error) *error = std::string("environment preset write error: ") + e.what();
        return false;
    }
}
bool EnvironmentPreset::loadFromFile(const std::filesystem::path& path, EnvironmentPreset& output, std::string* error) {
    try {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        if (ec || size == 0 || size > MaxFileBytes) { if (error) *error = "environment preset file is missing, empty, or exceeds 8 MiB"; return false; }
        std::ifstream in(path, std::ios::binary);
        if (!in) { if (error) *error = "cannot open environment preset"; return false; }
        std::string data(static_cast<std::size_t>(size), '\0');
        in.read(data.data(), static_cast<std::streamsize>(data.size()));
        if (!in || static_cast<std::size_t>(in.gcount()) != data.size()) { if (error) *error = "incomplete read of environment preset"; return false; }
        return fromJson(data, output, error);
    } catch (const std::exception& e) {
        if (error) *error = std::string("environment preset read error: ") + e.what();
        return false;
    }
}

} // namespace irrcry::engine
