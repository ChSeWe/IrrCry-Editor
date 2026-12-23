#include "core/CVarSystem.h"

#include <charconv>
#include <iomanip>
#include <sstream>

namespace irrcry::core {

CVarSystem& CVarSystem::instance() {
    static CVarSystem s_instance;
    return s_instance;
}

CVarSystem::CVarSystem() {
    registerDefaults();
}

void CVarSystem::registerDefaults() {
    registerBool("r_grid", true, "Show 3D editor ground grid");
    registerBool("r_wireframe", false, "Render scene meshes in wireframe");
    registerBool("r_profiler", true, "Show viewport profiling stats overlay");
    registerFloat("e_timeOfDay", 14.0f, "Environment Time of Day (0..24 hours)");
    registerFloat("e_fogDistance", 180.0f, "Atmospheric fog end distance");
    registerFloat("e_fogDensity", 0.01f, "Atmospheric fog density");
    registerFloat("p_gravity", -9.81f, "Physics gravity along Y axis");
    registerFloat("g_snapGrid", 0.5f, "Translation snap increment (0 = off)");
    registerFloat("g_snapAngle", 15.0f, "Rotation snap increment in degrees (0 = off)");
    registerBool("ai_enabled", true, "Enable AI Behavior Tree evaluation in Simulate mode");

    // 2D Engine & Unity PlayMode CVars
    registerBool("r_2dPixelPerfect", false, "Enable Unity 2D Pixel-Perfect Camera grid snapping");
    registerInt("r_2dGridSize", 32, "Native 2D viewport pixel grid & tile size");
    registerFloat("p_2dGravity", 980.0f, "Native 2D pixel gravity (+Y downwards)");
    registerBool("ed_fastPlayNoDomainReload", true, "Skip domain reload on Play-Mode enter (Unity Fast Play)");
    registerBool("ed_fastPlayNoSceneReload", false, "Keep live scene edits without full reload on Play");
    registerBool("r_physicsDebugDraw", false, "Render Jolt/Box2D physics wireframe colliders & raycasts");
}

void CVarSystem::registerBool(const std::string& name, bool def, const std::string& desc, CVarChangedCallback cb) {
    if (!m_cvars.contains(name)) m_order.push_back(name);
    m_cvars.insert_or_assign(name, CVarEntry{name, desc, CVarType::Bool, def, def, std::move(cb)});
}

void CVarSystem::registerInt(const std::string& name, std::int64_t def, const std::string& desc, CVarChangedCallback cb) {
    if (!m_cvars.contains(name)) m_order.push_back(name);
    m_cvars.insert_or_assign(name, CVarEntry{name, desc, CVarType::Int, def, def, std::move(cb)});
}

void CVarSystem::registerFloat(const std::string& name, float def, const std::string& desc, CVarChangedCallback cb) {
    if (!m_cvars.contains(name)) m_order.push_back(name);
    m_cvars.insert_or_assign(name, CVarEntry{name, desc, CVarType::Float, def, def, std::move(cb)});
}

void CVarSystem::registerString(const std::string& name, const std::string& def, const std::string& desc, CVarChangedCallback cb) {
    if (!m_cvars.contains(name)) m_order.push_back(name);
    m_cvars.insert_or_assign(name, CVarEntry{name, desc, CVarType::String, def, def, std::move(cb)});
}

bool CVarSystem::setFromString(const std::string& name, const std::string& valueText) {
    auto it = m_cvars.find(name);
    if (it == m_cvars.end()) {
        return false;
    }

    CVarEntry& entry = it->second;
    switch (entry.type) {
        case CVarType::Bool: {
            const bool b = (valueText == "1" || valueText == "true" || valueText == "on");
            entry.value = b;
            break;
        }
        case CVarType::Int: {
            std::int64_t v = 0;
            std::from_chars(valueText.data(), valueText.data() + valueText.size(), v);
            entry.value = v;
            break;
        }
        case CVarType::Float: {
            try {
                entry.value = std::stof(valueText);
            } catch (...) {
                return false;
            }
            break;
        }
        case CVarType::String:
            entry.value = valueText;
            break;
    }

    if (entry.onChanged) {
        entry.onChanged(entry.value);
    }
    return true;
}

bool CVarSystem::setFloat(const std::string& name, float val) {
    auto it = m_cvars.find(name);
    if (it == m_cvars.end() || it->second.type != CVarType::Float) return false;
    it->second.value = val;
    if (it->second.onChanged) it->second.onChanged(it->second.value);
    return true;
}

bool CVarSystem::setInt(const std::string& name, std::int64_t val) {
    auto it = m_cvars.find(name);
    if (it == m_cvars.end() || it->second.type != CVarType::Int) return false;
    it->second.value = val;
    if (it->second.onChanged) it->second.onChanged(it->second.value);
    return true;
}

bool CVarSystem::setBool(const std::string& name, bool val) {
    auto it = m_cvars.find(name);
    if (it == m_cvars.end() || it->second.type != CVarType::Bool) return false;
    it->second.value = val;
    if (it->second.onChanged) it->second.onChanged(it->second.value);
    return true;
}

bool CVarSystem::getBool(const std::string& name, bool fallback) const {
    auto it = m_cvars.find(name);
    if (it != m_cvars.end()) {
        if (const auto* p = std::get_if<bool>(&it->second.value)) return *p;
    }
    return fallback;
}

std::int64_t CVarSystem::getInt(const std::string& name, std::int64_t fallback) const {
    auto it = m_cvars.find(name);
    if (it != m_cvars.end()) {
        if (const auto* p = std::get_if<std::int64_t>(&it->second.value)) return *p;
    }
    return fallback;
}

float CVarSystem::getFloat(const std::string& name, float fallback) const {
    auto it = m_cvars.find(name);
    if (it != m_cvars.end()) {
        if (const auto* p = std::get_if<float>(&it->second.value)) return *p;
    }
    return fallback;
}

std::string CVarSystem::getString(const std::string& name, const std::string& fallback) const {
    auto it = m_cvars.find(name);
    if (it != m_cvars.end()) {
        if (const auto* p = std::get_if<std::string>(&it->second.value)) return *p;
    }
    return fallback;
}

std::string CVarSystem::formatValue(const std::string& name) const {
    auto it = m_cvars.find(name);
    if (it == m_cvars.end()) return "";

    std::ostringstream oss;
    oss << std::setprecision(4);
    switch (it->second.type) {
        case CVarType::Bool:   return getBool(name) ? "1" : "0";
        case CVarType::Int:    oss << getInt(name); return oss.str();
        case CVarType::Float:  oss << getFloat(name); return oss.str();
        case CVarType::String: return getString(name);
    }
    return "";
}

std::optional<CVarEntry> CVarSystem::find(const std::string& name) const {
    auto it = m_cvars.find(name);
    if (it == m_cvars.end()) return std::nullopt;
    return it->second;
}

std::vector<CVarEntry> CVarSystem::allCVars() const {
    std::vector<CVarEntry> out;
    out.reserve(m_order.size());
    for (const auto& name : m_order) {
        if (auto it = m_cvars.find(name); it != m_cvars.end()) {
            out.push_back(it->second);
        }
    }
    return out;
}

} // namespace irrcry::core
