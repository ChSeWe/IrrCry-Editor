#pragma once
#include <cstddef>

struct IrrCrySyclEvent;
struct IrrCrySyclTemporalParams {
    int inputWidth{};
    int inputHeight{};
    int outputWidth{};
    int outputHeight{};
    float historyWeight{0.88f};
    float jitterX{};
    float jitterY{};
    int useMotion{};
    int useDepth{};
    int useReactive{};
    int reversedZ{};
};

extern "C" {
IrrCrySyclEvent* irrcry_sycl_temporal_upscale(
    const float* currentRgba, const float* historyRgba,
    const float* motionX, const float* motionY,
    const float* currentDepth, const float* historyDepth,
    const float* reactiveMask, const float* historyConfidence,
    const float* historyVariance, float* outputRgba,
    float* outputConfidence, float* outputVariance,
    const IrrCrySyclTemporalParams* params);
IrrCrySyclEvent* irrcry_sycl_temporal_blend(const float* current, const float* history,
                                            const float* reactive, float* output,
                                            std::size_t pixelCount, float historyWeight);
int irrcry_sycl_event_complete(IrrCrySyclEvent* token);
void irrcry_sycl_event_wait(IrrCrySyclEvent* token);
void irrcry_sycl_event_release(IrrCrySyclEvent* token);
}
