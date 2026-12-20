#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace irrcry::core {

enum class CVarType : std::uint8_t {
    Bool = 0,
    Int,
    Float,
    String
};

using CVarValue = std::variant<bool, std::int64_t, float, std::string>;
using CVarChangedCallback = std::function<void(const CVarValue&)>;

struct CVarEntry {
    std::string name;
    std::string description;
    CVarType type{CVarType::Float};
    CVarValue value{0.0f};
    CVarValue defaultValue{0.0f};
    CVarChangedCallback onChanged;
};

/**
 * @brief Qt-free Console Variable (CVar) registry modeled after CRYENGINE CVars.
 */
class CVarSystem final {
public:
    static CVarSystem& instance();

    void registerBool(const std::string& name, bool def, const std::string& desc, CVarChangedCallback cb = nullptr);
    void registerInt(const std::string& name, std::int64_t def, const std::string& desc, CVarChangedCallback cb = nullptr);
    void registerFloat(const std::string& name, float def, const std::string& desc, CVarChangedCallback cb = nullptr);
    void registerString(const std::string& name, const std::string& def, const std::string& desc, CVarChangedCallback cb = nullptr);

    bool setFromString(const std::string& name, const std::string& valueText);
    bool setFloat(const std::string& name, float val);
    bool setInt(const std::string& name, std::int64_t val);
    bool setBool(const std::string& name, bool val);

    [[nodiscard]] bool getBool(const std::string& name, bool fallback = false) const;
    [[nodiscard]] std::int64_t getInt(const std::string& name, std::int64_t fallback = 0) const;
    [[nodiscard]] float getFloat(const std::string& name, float fallback = 0.0f) const;
    [[nodiscard]] std::string getString(const std::string& name, const std::string& fallback = "") const;
    [[nodiscard]] std::string formatValue(const std::string& name) const;

    [[nodiscard]] std::optional<CVarEntry> find(const std::string& name) const;
    [[nodiscard]] std::vector<CVarEntry> allCVars() const;

private:
    CVarSystem();
    void registerDefaults();

    std::vector<std::string> m_order;
    std::unordered_map<std::string, CVarEntry> m_cvars;
};

} // namespace irrcry::core
