#include "engine/AudioService.h"
#include "runtime/Profiler.h"

#include <cassert>
#include <cmath>
#include <iostream>

namespace {
class CaptureBackend final : public irrcry::engine::IAudioBackend {
public:
    std::string backendName() const override { return "Capture"; }
    void playTrigger(const std::string&, float gain) override { lastGain = gain; ++plays; }
    void stopTrigger(const std::string&) override { ++stops; }
    void stopAll() override { ++stopAllCalls; }
    float lastGain{0.0f};
    int plays{0};
    int stops{0};
    int stopAllCalls{0};
};
}

int main() {
    irrcry::engine::AudioService audio;
    auto backend = std::make_unique<CaptureBackend>();
    auto* capture = backend.get();
    audio.setBackend(std::move(backend));
    audio.setMasterVolume(0.5f);
    audio.setBusVolume(irrcry::engine::AudioBus::SFX, 0.4f);
    auto& profiler = irrcry::runtime::Profiler::global();
    profiler.reset("Audio.PlayTrigger");
    profiler.reset("Audio.StopTrigger");
    profiler.reset("Audio.StopAll");
    assert(audio.playTrigger("impact", {3,0,0}, {0,0,0}, 10.0f, false, irrcry::engine::AudioBus::SFX));
#if !defined(IRCRY_PROFILER_ENABLED) || IRCRY_PROFILER_ENABLED
    assert(profiler.stats("Audio.PlayTrigger").samples == 1u);
#else
    assert(profiler.stats("Audio.PlayTrigger").samples == 0u);
#endif
    assert(capture->plays == 1);
    assert(std::abs(capture->lastGain - 0.14f) < 0.001f);
    assert(audio.activeTriggers().contains("impact"));
    assert(audio.stopTrigger("impact") && capture->stops == 1);
    audio.stopAll();
#if !defined(IRCRY_PROFILER_ENABLED) || IRCRY_PROFILER_ENABLED
    assert(profiler.stats("Audio.StopTrigger").samples == 1u);
    assert(profiler.stats("Audio.StopAll").samples == 1u);
#else
    assert(profiler.stats("Audio.StopTrigger").samples == 0u);
    assert(profiler.stats("Audio.StopAll").samples == 0u);
#endif
    assert(capture->stopAllCalls == 1);
    std::cout << "Audio service tests passed.\n";
    return 0;
}
