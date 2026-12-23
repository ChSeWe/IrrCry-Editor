#include "engine/EnvironmentPreset.h"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>

using namespace irrcry::engine;

int main() {
    EnvironmentPreset preset;
    preset.name = "Night Cycle";
    preset.settings.fogDensity = 0.02f;
    preset.settings.wind = {1.0f, 0.0f, 2.0f};

    auto& fog = preset.ensureCurve(EnvironmentProperty::FogDensity);
    assert(fog.upsert({6.0f, 0.0f, EnvironmentInterpolation::Linear, 0.0f, 0.0f}));
    assert(fog.upsert({18.0f, 0.08f, EnvironmentInterpolation::Linear, 0.0f, 0.0f}));
    assert(std::abs(fog.evaluate(12.0f, -1.0f) - 0.04f) < 1.0e-5f);
    assert(std::abs(fog.evaluate(0.0f, -1.0f) - 0.04f) < 1.0e-5f);
    assert(std::abs(fog.evaluate(24.0f, -1.0f) - 0.04f) < 1.0e-5f);

    auto& wind = preset.ensureCurve(EnvironmentProperty::WindX);
    assert(wind.upsert({0.0f, -3.0f, EnvironmentInterpolation::Step, 0.0f, 0.0f}));
    assert(wind.upsert({12.0f, 3.0f, EnvironmentInterpolation::Smooth, 0.0f, 0.0f}));
    const auto midnight = preset.evaluate(0.0f);
    const auto noon = preset.evaluate(12.0f);
    assert(std::abs(midnight.wind.x + 3.0f) < 1.0e-5f);
    assert(std::abs(noon.wind.x - 3.0f) < 1.0e-5f);

    auto& hermite = preset.ensureCurve(EnvironmentProperty::FogEnd);
    assert(hermite.upsert({2.0f, 100.0f, EnvironmentInterpolation::CubicHermite, 0.0f, 8.0f}));
    assert(hermite.upsert({10.0f, 220.0f, EnvironmentInterpolation::Linear, -2.0f, 0.0f}));
    assert(std::isfinite(hermite.evaluate(6.0f, 140.0f)));

    // Duplicate timestamps replace rather than creating unstable ordering.
    assert(fog.upsert({6.0f, 0.01f, EnvironmentInterpolation::Linear, 0.0f, 0.0f}));
    assert(fog.keys.size() == 2);
    assert(!fog.upsert({std::numeric_limits<float>::quiet_NaN(), 1.0f}));
    assert(!fog.upsert({1.0f, std::numeric_limits<float>::infinity()}));

    const std::string json = preset.toJson();
    EnvironmentPreset decoded;
    std::string error;
    assert(EnvironmentPreset::fromJson(json, decoded, &error));
    assert(decoded.name == preset.name);
    assert(decoded.curves.size() == preset.curves.size());
    assert(std::abs(decoded.evaluate(12.0f).fogDensity - preset.evaluate(12.0f).fogDensity) < 1.0e-5f);

    EnvironmentPreset unchanged;
    unchanged.name = "unchanged";
    assert(!EnvironmentPreset::fromJson("{\"format\":\"wrong\"}", unchanged, &error));
    assert(unchanged.name == "unchanged");

    const auto path = std::filesystem::temp_directory_path() / "irrcry_environment_preset_test.env";
    assert(EnvironmentPreset::saveToFile(path, preset, &error));
    EnvironmentPreset loaded;
    assert(EnvironmentPreset::loadFromFile(path, loaded, &error));
    assert(loaded.name == preset.name);
    std::error_code ec;
    std::filesystem::remove(path, ec);

    std::cout << "Environment preset tests passed\n";
    return 0;
}
