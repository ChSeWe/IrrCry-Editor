#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::material::animated {

enum class TrackType : std::uint8_t { Scalar, Color, Emissive, Dissolve };
struct Key { float time{}; float value{}; };
struct Track {
    std::string name;
    TrackType type{TrackType::Scalar};
    std::vector<Key> keys;
};

struct Evaluation {
    int flipbookFrame{};
    int flipbookColumn{};
    int flipbookRow{};
    std::array<float, 4> flipbookUv{0.0f, 0.0f, 1.0f, 1.0f};
    float uvOffsetX{};
    float uvOffsetY{};
    float uvRotationDeg{};
    float uvDistortion{};
    std::unordered_map<std::string, float> parameters;
};

struct Definition {
    std::uint32_t version{1};
    int flipbookColumns{1};
    int flipbookRows{1};
    float flipbookFps{};
    bool flipbookLoop{true};
    float uvPanX{};
    float uvPanY{};
    float uvRotationDeg{}; // Degrees per second.
    float uvDistortion{};
    std::vector<Track> tracks;

    bool validate(std::string* error = nullptr) const;
    std::unordered_map<std::string, float> evaluate(float time) const;
    Evaluation evaluateFrame(float time) const;
    std::string uniformName(const Track& track) const;
    std::string toJson() const;
    static bool fromJson(const std::string& json, Definition& output, std::string* error = nullptr);
    std::string glsl330() const;
};

} // namespace irrcry::material::animated
