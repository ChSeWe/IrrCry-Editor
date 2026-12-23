#pragma once

#include "engine/EnvironmentSettings.h"

#include <cstddef>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

namespace irrcry::engine {

enum class EnvironmentProperty : unsigned char {
    FogStart = 0,
    FogEnd,
    FogDensity,
    FogRed,
    FogGreen,
    FogBlue,
    WindX,
    WindY,
    WindZ
};

enum class EnvironmentInterpolation : unsigned char {
    Step = 0,
    Linear,
    Smooth,
    CubicHermite
};

struct EnvironmentKeyframe {
    float hour{};              // local time of day, [0, 24)
    float value{};
    EnvironmentInterpolation interpolation{EnvironmentInterpolation::Smooth};
    float tangentIn{};         // value units per hour
    float tangentOut{};        // value units per hour
};

struct EnvironmentCurve {
    EnvironmentProperty property{EnvironmentProperty::FogDensity};
    std::vector<EnvironmentKeyframe> keys;

    /** Inserts or replaces a key at an hour; rejects non-finite data. */
    bool upsert(EnvironmentKeyframe key);
    bool eraseAt(std::size_t index);
    [[nodiscard]] float evaluate(float hour, float fallback) const noexcept;
};

/**
 * @brief Versioned, portable .env preset with cyclic 24-hour curves.
 *
 * The file format is JSON to make presets diffable and merge-friendly. All numeric
 * values are finite and bounded while loading; malformed or oversized files fail
 * without mutating the caller's existing preset.
 */
struct EnvironmentPreset {
    static constexpr unsigned FormatVersion = 1;
    static constexpr std::size_t MaxCurves = 64;
    static constexpr std::size_t MaxKeysPerCurve = 4096;
    static constexpr std::size_t MaxFileBytes = 8u * 1024u * 1024u;

    std::string name{"Default"};
    EnvironmentSettings settings{};
    // deque keeps references returned by ensureCurve() stable as more properties are added.
    std::deque<EnvironmentCurve> curves;

    [[nodiscard]] EnvironmentSettings evaluate(float hour) const noexcept;
    [[nodiscard]] EnvironmentCurve* findCurve(EnvironmentProperty property) noexcept;
    [[nodiscard]] const EnvironmentCurve* findCurve(EnvironmentProperty property) const noexcept;
    EnvironmentCurve& ensureCurve(EnvironmentProperty property);

    [[nodiscard]] std::string toJson() const;
    [[nodiscard]] static bool fromJson(const std::string& json, EnvironmentPreset& output,
                                       std::string* error = nullptr);
    [[nodiscard]] static bool saveToFile(const std::filesystem::path& path,
                                         const EnvironmentPreset& preset,
                                         std::string* error = nullptr);
    [[nodiscard]] static bool loadFromFile(const std::filesystem::path& path,
                                           EnvironmentPreset& output,
                                           std::string* error = nullptr);
};

[[nodiscard]] const char* toString(EnvironmentProperty property) noexcept;
[[nodiscard]] bool environmentPropertyFromString(const std::string& value,
                                                 EnvironmentProperty& output) noexcept;
[[nodiscard]] const char* toString(EnvironmentInterpolation interpolation) noexcept;
[[nodiscard]] bool environmentInterpolationFromString(const std::string& value,
                                                      EnvironmentInterpolation& output) noexcept;
[[nodiscard]] float environmentValue(const EnvironmentSettings& settings,
                                     EnvironmentProperty property) noexcept;
void setEnvironmentValue(EnvironmentSettings& settings, EnvironmentProperty property,
                         float value) noexcept;

} // namespace irrcry::engine
