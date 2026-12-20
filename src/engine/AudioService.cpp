#include "engine/AudioService.h"
#include "core/Logger.h"
#include "runtime/Profiler.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace irrcry::engine {

namespace {

class NullAudioBackend final : public IAudioBackend {
public:
    [[nodiscard]] std::string backendName() const override { return "Disabled"; }
    void playTrigger(const std::string&, float) override {}
    void stopTrigger(const std::string&) override {}
    void stopAll() override {}
};

#if !defined(IRRCRY_ENABLE_AUDIO) || IRRCRY_ENABLE_AUDIO
class DefaultAudioBackend final : public IAudioBackend {
public:
    [[nodiscard]] std::string backendName() const override {
#ifdef _WIN32
        return "ACE-WinMM";
#else
        return "ACE-Console";
#endif
    }

    void playTrigger(const std::string& triggerName, float gain) override {
        core::Logger::instance().info(
            "[ACE/" + backendName() + "] Play '" + triggerName +
            "' (gain=" + std::to_string(gain) + ")"
        );
#ifdef _WIN32
        // If trigger corresponds to an existing .wav in assets/audio/, play asynchronously
        const std::filesystem::path wavPath = std::filesystem::path("assets/audio") / (triggerName + ".wav");
        if (std::filesystem::exists(wavPath)) {
            PlaySoundW(wavPath.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
        }
#else
        (void)gain;
#endif
    }

    void stopTrigger(const std::string& triggerName) override {
        core::Logger::instance().info("[ACE/" + backendName() + "] Stop '" + triggerName + "'");
#ifdef _WIN32
        PlaySoundW(nullptr, nullptr, 0);
#endif
    }

    void stopAll() override {
#ifdef _WIN32
        PlaySoundW(nullptr, nullptr, 0);
#endif
    }
};
#endif

} // namespace

AudioService::AudioService()
#if defined(IRRCRY_ENABLE_AUDIO) && IRRCRY_ENABLE_AUDIO
    : m_backend(std::make_unique<DefaultAudioBackend>()) {}
#else
    : m_backend(std::make_unique<NullAudioBackend>()) {}
#endif

void AudioService::setBackend(std::unique_ptr<IAudioBackend> backend) {
    if (backend) {
        m_backend = std::move(backend);
    }
}

std::string AudioService::activeBackendName() const {
    return m_backend ? m_backend->backendName() : "None";
}

bool AudioService::playTrigger(
    const std::string& triggerName,
    const core::Vec3& sourcePos,
    const core::Vec3& listenerPos,
    float maxDistance,
    bool occluded,
    AudioBus bus
) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Audio.PlayTrigger");
    if (triggerName.empty() || !m_backend) return false;

    const float dx = sourcePos.x - listenerPos.x;
    const float dy = sourcePos.y - listenerPos.y;
    const float dz = sourcePos.z - listenerPos.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

    float attenuation = 1.0f;
    if (maxDistance > 0.1f) {
        attenuation = std::clamp(1.0f - (dist / maxDistance), 0.05f, 1.0f);
    }
    if (occluded) {
        attenuation *= 0.45f;
    }

    const auto busGain = busVolume(bus);
    const float masterGain = m_masterVolume;
    m_activeTriggers.insert(triggerName);
    m_backend->playTrigger(triggerName, attenuation * busGain * masterGain);
    return true;
}

bool AudioService::stopTrigger(const std::string& triggerName) {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Audio.StopTrigger");
    if (triggerName.empty() || !m_backend) return false;
    m_activeTriggers.erase(triggerName);
    m_backend->stopTrigger(triggerName);
    return true;
}

void AudioService::stopAll() {
    runtime::Profiler::Scope profile(runtime::Profiler::global(), "Audio.StopAll");
    m_activeTriggers.clear();
    if (m_backend) {
        m_backend->stopAll();
    }
}

void AudioService::setMasterVolume(float volume) noexcept {
    m_masterVolume = std::clamp(std::isfinite(volume) ? volume : 0.0f, 0.0f, 1.0f);
}

void AudioService::setBusVolume(AudioBus bus, float volume) noexcept {
    const auto index = static_cast<std::size_t>(bus);
    if (index >= m_busVolumes.size() || bus == AudioBus::Master) return;
    m_busVolumes[index] = std::clamp(std::isfinite(volume) ? volume : 0.0f, 0.0f, 1.0f);
}

float AudioService::busVolume(AudioBus bus) const noexcept {
    if (bus == AudioBus::Master) return 1.0f;
    const auto index = static_cast<std::size_t>(bus);
    return index < m_busVolumes.size() ? m_busVolumes[index] : 1.0f;
}

} // namespace irrcry::engine
