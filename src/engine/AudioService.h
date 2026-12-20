#pragma once

#include "core/Types.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_set>

namespace irrcry::engine {

enum class AudioBus : std::uint8_t { Master = 0, Music, SFX, UI, Ambient, Count };

/**
 * @brief Abstracted Audio Controls Editor (ACE) backend interface
 *        (allowing Wwise/FMOD/SDL/WinMM swap without touching FlowGraph or UI).
 */
class IAudioBackend {
public:
    virtual ~IAudioBackend() = default;
    [[nodiscard]] virtual std::string backendName() const = 0;
    virtual void playTrigger(const std::string& triggerName, float gain) = 0;
    virtual void stopTrigger(const std::string& triggerName) = 0;
    virtual void stopAll() = 0;
};

/**
 * @brief CryEngine Audio Translation Layer (ATL / ACE) service with occlusion
 *        and distance attenuation calculation.
 */
class AudioService final {
public:
    AudioService();

    void setBackend(std::unique_ptr<IAudioBackend> backend);
    [[nodiscard]] std::string activeBackendName() const;

    bool playTrigger(
        const std::string& triggerName,
        const core::Vec3& sourcePos = {},
        const core::Vec3& listenerPos = {},
        float maxDistance = 35.0f,
        bool occluded = false,
        AudioBus bus = AudioBus::SFX
    );
    void setMasterVolume(float volume) noexcept;
    void setBusVolume(AudioBus bus, float volume) noexcept;
    [[nodiscard]] float masterVolume() const noexcept { return m_masterVolume; }
    [[nodiscard]] float busVolume(AudioBus bus) const noexcept;
    bool stopTrigger(const std::string& triggerName);
    void stopAll();

    [[nodiscard]] const std::unordered_set<std::string>& activeTriggers() const noexcept {
        return m_activeTriggers;
    }

private:
    std::unique_ptr<IAudioBackend> m_backend;
    std::unordered_set<std::string> m_activeTriggers;
    std::array<float, static_cast<std::size_t>(AudioBus::Count)> m_busVolumes{1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float m_masterVolume{1.0f};
};

} // namespace irrcry::engine
