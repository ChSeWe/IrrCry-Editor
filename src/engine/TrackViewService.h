#pragma once

#include "core/SceneBridge.h"
#include "core/Types.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace irrcry::engine {

enum class TrackProperty : std::uint8_t {
    PositionX = 0, PositionY, PositionZ, RotY, Visible, RotX, RotZ, ScaleX, ScaleY, ScaleZ
};
enum class TrackInterpolation : std::uint8_t { Step = 0, Linear, Smooth, CubicHermite };
enum class SequencePlaybackMode : std::uint8_t { Once = 0, Loop, PingPong };

[[nodiscard]] inline std::string toString(TrackProperty prop) {
    switch (prop) {
        case TrackProperty::PositionX: return "PositionX"; case TrackProperty::PositionY: return "PositionY";
        case TrackProperty::PositionZ: return "PositionZ"; case TrackProperty::RotY: return "RotationY";
        case TrackProperty::Visible: return "Visible"; case TrackProperty::RotX: return "RotationX";
        case TrackProperty::RotZ: return "RotationZ"; case TrackProperty::ScaleX: return "ScaleX";
        case TrackProperty::ScaleY: return "ScaleY"; case TrackProperty::ScaleZ: return "ScaleZ";
    }
    return "PositionX";
}
[[nodiscard]] bool trackPropertyFromString(const std::string& value, TrackProperty& out) noexcept;
[[nodiscard]] std::string toString(TrackInterpolation mode);
[[nodiscard]] bool trackInterpolationFromString(const std::string& value, TrackInterpolation& out) noexcept;

struct TrackKeyframe {
    float timeSec{0.0f};
    float value{0.0f};
    bool smooth{true}; // Legacy field retained for old editor callers and serialized sequences.
    TrackInterpolation interpolation{TrackInterpolation::Smooth};
    float tangentIn{0.0f};  // value units per second
    float tangentOut{0.0f}; // value units per second
};
struct EntityTrack { core::EntityId entityId; TrackProperty property{TrackProperty::PositionX}; std::vector<TrackKeyframe> keys; };
struct SequenceMarker { float timeSec{0.0f}; std::string name; std::string payload; };
struct TrackSequence {
    std::string name{"Cutscene_01"};
    float durationSec{10.0f};
    float frameRate{30.0f};
    bool looping{true}; // Compatibility alias: true means Loop unless playbackMode was explicitly changed.
    SequencePlaybackMode playbackMode{SequencePlaybackMode::Loop};
    std::vector<EntityTrack> tracks;
    std::vector<SequenceMarker> markers;
};

/** Qt-free cinematic sequencer with deterministic interpolation and marker events. */
class TrackViewService final {
public:
    using MarkerCallback = std::function<void(const SequenceMarker&)>;

    void clear();
    void addKeyframe(core::EntityId entityId, TrackProperty prop, float timeSec, float value,
                     bool smooth = true, TrackInterpolation interpolation = TrackInterpolation::Smooth,
                     float tangentIn = 0.0f, float tangentOut = 0.0f);
    bool setKeyframeInterpolation(core::EntityId entityId, TrackProperty prop, std::size_t keyIndex,
                                  TrackInterpolation interpolation, float tangentIn = 0.0f, float tangentOut = 0.0f);
    void removeTrack(std::size_t trackIndex);
    void addMarker(SequenceMarker marker);
    bool removeMarker(std::size_t markerIndex);
    void setMarkerCallback(MarkerCallback callback) { m_markerCallback = std::move(callback); }

    void setSequenceName(const std::string& name) { if (!name.empty()) m_sequence.name = name; }
    void setDuration(float seconds);
    void setFrameRate(float fps) noexcept;
    void setLooping(bool loop) noexcept { m_sequence.looping = loop; m_sequence.playbackMode = loop ? SequencePlaybackMode::Loop : SequencePlaybackMode::Once; }
    void setPlaybackMode(SequencePlaybackMode mode) noexcept { m_sequence.playbackMode = mode; m_sequence.looping = mode == SequencePlaybackMode::Loop; }

    void play() noexcept { m_playing = true; }
    void pause() noexcept { m_playing = false; }
    void stop() noexcept { m_playing = false; m_currentTime = 0.0f; m_playDirection = 1; }
    void setCurrentTime(float timeSec);
    [[nodiscard]] float snapTimeToFrame(float timeSec) const noexcept;

    [[nodiscard]] bool isPlaying() const noexcept { return m_playing; }
    [[nodiscard]] float currentTime() const noexcept { return m_currentTime; }
    [[nodiscard]] const TrackSequence& sequence() const noexcept { return m_sequence; }

    void evaluateAt(float timeSec, core::ISceneBridge& sceneBridge) const;
    void tick(float deltaSec, core::ISceneBridge& sceneBridge);
    [[nodiscard]] static float evaluateTrackValue(const EntityTrack& track, float timeSec);

    [[nodiscard]] std::string toJson() const;
    [[nodiscard]] static bool fromJson(const std::string& json, TrackSequence& output, std::string* error = nullptr);
    [[nodiscard]] static bool saveToFile(const std::filesystem::path& path, const TrackSequence& sequence, std::string* error = nullptr);
    [[nodiscard]] static bool loadFromFile(const std::filesystem::path& path, TrackSequence& output, std::string* error = nullptr);

private:
    void emitMarkers(float from, float to, bool includeFrom = false) const;
    TrackSequence m_sequence;
    float m_currentTime{0.0f};
    int m_playDirection{1};
    bool m_playing{false};
    MarkerCallback m_markerCallback;
};

} // namespace irrcry::engine
