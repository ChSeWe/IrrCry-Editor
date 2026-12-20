#include <sycl/sycl.hpp>
#include "graphics/upscaling/AdaptiveCppTemporalKernelApi.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <utility>

// AdaptiveCpp/SYCL kernel entry points. All pointers must already refer to
// memory accessible to the selected SYCL backend (USM or imported GL memory).
// OpenGL fence/import/release ownership belongs to the platform interop adapter;
// this translation unit deliberately never calls glFinish() or queue.wait().
namespace {
std::once_flag g_runtimeConfigOnce;

void configureSubmissionModeBeforeFirstQueue() noexcept {
    std::call_once(g_runtimeConfigOnce, [] {
#if defined(IRRCRY_SYCL_INSTANT_SUBMISSION) && IRRCRY_SYCL_INSTANT_SUBMISSION
#  if defined(_WIN32)
        if (std::getenv("ACPP_RT_SCHEDULER") == nullptr)
            (void)_putenv_s("ACPP_RT_SCHEDULER", "direct");
#  else
        if (std::getenv("ACPP_RT_SCHEDULER") == nullptr)
            (void)::setenv("ACPP_RT_SCHEDULER", "direct", 0);
#  endif
#endif
    });
}
}

extern "C" {
struct IrrCrySyclEvent {
    sycl::queue queue;
    sycl::event event;
    explicit IrrCrySyclEvent(sycl::queue q) : queue(std::move(q)) {}
};

static inline float clamp01(float value) { return sycl::clamp(value, 0.0f, 1.0f); }

static inline float sampleScalar(const float* image, int width, int height, float x, float y) {
    if (!image || width <= 0 || height <= 0) return 0.0f;
    x = sycl::clamp(x, 0.0f, static_cast<float>(width - 1));
    y = sycl::clamp(y, 0.0f, static_cast<float>(height - 1));
    const int x0 = static_cast<int>(sycl::floor(x));
    const int y0 = static_cast<int>(sycl::floor(y));
    const int x1 = sycl::min(x0 + 1, width - 1);
    const int y1 = sycl::min(y0 + 1, height - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    const float a = image[y0 * width + x0];
    const float b = image[y0 * width + x1];
    const float c = image[y1 * width + x0];
    const float d = image[y1 * width + x1];
    return (a + (b - a) * tx) * (1.0f - ty) + (c + (d - c) * tx) * ty;
}

static inline float sampleChannel(const float* image, int width, int height,
                                  float x, float y, int channel) {
    if (!image || width <= 0 || height <= 0) return 0.0f;
    x = sycl::clamp(x, 0.0f, static_cast<float>(width - 1));
    y = sycl::clamp(y, 0.0f, static_cast<float>(height - 1));
    const int x0 = static_cast<int>(sycl::floor(x));
    const int y0 = static_cast<int>(sycl::floor(y));
    const int x1 = sycl::min(x0 + 1, width - 1);
    const int y1 = sycl::min(y0 + 1, height - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    const auto at = [&](int px, int py) { return image[(py * width + px) * 4 + channel]; };
    const float a = at(x0, y0);
    const float b = at(x1, y0);
    const float c = at(x0, y1);
    const float d = at(x1, y1);
    return (a + (b - a) * tx) * (1.0f - ty) + (c + (d - c) * tx) * ty;
}

} // extern "C" helper declarations

template <class CurrentSampler>
static inline void processTemporalPixel(
    const float* historyRgba, const float* motionX, const float* motionY,
    const float* currentDepth, const float* historyDepth, const float* reactiveMask,
    const float* historyConfidence, const float* historyVariance,
    float* outputRgba, float* outputConfidence, float* outputVariance,
    const IrrCrySyclTemporalParams& params, int outX, int outY, CurrentSampler sampleCurrent) {
    const float sourceX = (static_cast<float>(outX) + 0.5f) *
        static_cast<float>(params.inputWidth) / static_cast<float>(params.outputWidth) -
        0.5f - params.jitterX;
    const float sourceY = (static_cast<float>(outY) + 0.5f) *
        static_cast<float>(params.inputHeight) / static_cast<float>(params.outputHeight) -
        0.5f - params.jitterY;

    float current[4];
    for (int channel = 0; channel < 4; ++channel)
        current[channel] = sampleCurrent(sourceX, sourceY, channel);

    float minimum[3] = {current[0], current[1], current[2]};
    float maximum[3] = {current[0], current[1], current[2]};
    for (int oy = -1; oy <= 1; ++oy) {
        for (int ox = -1; ox <= 1; ++ox) {
            for (int channel = 0; channel < 3; ++channel) {
                const float value = sampleCurrent(sourceX + static_cast<float>(ox),
                                                  sourceY + static_cast<float>(oy), channel);
                minimum[channel] = sycl::min(minimum[channel], value);
                maximum[channel] = sycl::max(maximum[channel], value);
            }
        }
    }

    float motionOffsetX = 0.0f;
    float motionOffsetY = 0.0f;
    if (params.useMotion && motionX && motionY) {
        motionOffsetX = sampleScalar(motionX, params.inputWidth, params.inputHeight, sourceX, sourceY);
        motionOffsetY = sampleScalar(motionY, params.inputWidth, params.inputHeight, sourceX, sourceY);
    }
    const float historyX = static_cast<float>(outX) - motionOffsetX;
    const float historyY = static_cast<float>(outY) - motionOffsetY;
    const bool historyInBounds = historyX >= 0.0f && historyY >= 0.0f &&
        historyX <= static_cast<float>(params.outputWidth - 1) &&
        historyY <= static_cast<float>(params.outputHeight - 1);

    float reactive = 0.0f;
    if (params.useReactive && reactiveMask)
        reactive = clamp01(sampleScalar(reactiveMask, params.inputWidth, params.inputHeight, sourceX, sourceY));

    float depthError = 0.0f;
    bool disoccluded = !historyInBounds;
    if (params.useDepth && currentDepth && historyDepth && historyInBounds) {
        const float currentZ = sampleScalar(currentDepth, params.inputWidth, params.inputHeight, sourceX, sourceY);
        const float previousZ = sampleScalar(historyDepth, params.outputWidth, params.outputHeight, historyX, historyY);
        const float threshold = sycl::max(0.001f, sycl::fabs(currentZ) * 0.02f);
        depthError = sycl::fabs(currentZ - previousZ) / threshold;
        if (!sycl::isfinite(currentZ) || !sycl::isfinite(previousZ) || depthError > 1.0f)
            disoccluded = true;
    }

    // Per-pixel scalar Kalman confidence. High motion/reactivity/depth error lowers
    // observation confidence; disocclusion immediately invalidates accumulated history.
    const float motionMagnitude = sycl::sqrt(motionOffsetX * motionOffsetX + motionOffsetY * motionOffsetY);
    float measurement = (1.0f - reactive) * sycl::exp(-motionMagnitude * 0.035f);
    if (params.useDepth && currentDepth && historyDepth)
        measurement *= sycl::exp(-sycl::min(depthError, 8.0f) * 0.35f);
    measurement = clamp01(measurement);

    const std::size_t pixel = static_cast<std::size_t>(outY) *
        static_cast<std::size_t>(params.outputWidth) + static_cast<std::size_t>(outX);
    const float priorConfidence = historyConfidence && historyInBounds
        ? sampleScalar(historyConfidence, params.outputWidth, params.outputHeight, historyX, historyY) : 0.0f;
    const float priorVariance = historyVariance && historyInBounds
        ? sycl::max(0.0001f, sampleScalar(historyVariance, params.outputWidth, params.outputHeight, historyX, historyY))
        : 1.0f;
    const float predictedVariance = sycl::min(1.0f, priorVariance + 0.02f);
    const float measurementNoise = 0.02f + 0.48f * (1.0f - measurement);
    const float kalmanGain = predictedVariance / (predictedVariance + measurementNoise);
    float confidence = priorConfidence + kalmanGain * (measurement - priorConfidence);
    float variance = (1.0f - kalmanGain) * predictedVariance;
    if (!historyConfidence || !historyVariance) { confidence = measurement; variance = 0.05f; }
    if (disoccluded) { confidence = 0.0f; variance = 1.0f; }
    confidence = clamp01(confidence);
    variance = sycl::clamp(variance, 0.0001f, 1.0f);
    if (outputConfidence) outputConfidence[pixel] = confidence;
    if (outputVariance) outputVariance[pixel] = variance;

    float historyWeight = clamp01(params.historyWeight) * (1.0f - reactive) * confidence;
    if (!historyRgba || !historyInBounds || disoccluded) historyWeight = 0.0f;

    const std::size_t outputIndex = pixel * 4;
    for (int channel = 0; channel < 3; ++channel) {
        float history = current[channel];
        if (historyWeight > 0.0f) {
            history = sampleChannel(historyRgba, params.outputWidth, params.outputHeight,
                                    historyX, historyY, channel);
            history = sycl::clamp(history, minimum[channel], maximum[channel]);
        }
        outputRgba[outputIndex + static_cast<std::size_t>(channel)] =
            current[channel] * (1.0f - historyWeight) + history * historyWeight;
    }
    outputRgba[outputIndex + 3] = current[3];
    (void)params.reversedZ; // Depth is linearized before entering this pass.
}

extern "C" {
IrrCrySyclEvent* irrcry_sycl_temporal_upscale(
    const float* currentRgba,
    const float* historyRgba,
    const float* motionX,
    const float* motionY,
    const float* currentDepth,
    const float* historyDepth,
    const float* reactiveMask,
    const float* historyConfidence,
    const float* historyVariance,
    float* outputRgba,
    float* outputConfidence,
    float* outputVariance,
    const IrrCrySyclTemporalParams* paramsPointer) {
    if (!currentRgba || !outputRgba || !paramsPointer) return nullptr;
    const IrrCrySyclTemporalParams params = *paramsPointer;
    if (params.inputWidth <= 0 || params.inputHeight <= 0 ||
        params.outputWidth <= 0 || params.outputHeight <= 0) return nullptr;

    const std::size_t outputPixels = static_cast<std::size_t>(params.outputWidth) *
                                     static_cast<std::size_t>(params.outputHeight);
    try {
        configureSubmissionModeBeforeFirstQueue();
        auto token = std::make_unique<IrrCrySyclEvent>(sycl::queue{sycl::default_selector_v});
        const bool tiledGpuPath = token->queue.get_device().is_gpu() &&
            params.inputWidth <= params.outputWidth && params.inputHeight <= params.outputHeight;

        if (tiledGpuPath) {
            constexpr int Workgroup = 8;
            constexpr int Tile = 16;
            token->event = token->queue.submit([=](sycl::handler& handler) {
                sycl::local_accessor<float, 1> tile(sycl::range<1>(Tile * Tile * 4), handler);
                const sycl::range<2> localRange(Workgroup, Workgroup);
                const sycl::range<2> globalRange(
                    static_cast<std::size_t>((params.outputHeight + Workgroup - 1) / Workgroup * Workgroup),
                    static_cast<std::size_t>((params.outputWidth + Workgroup - 1) / Workgroup * Workgroup));
                handler.parallel_for(sycl::nd_range<2>(globalRange, localRange), [=](sycl::nd_item<2> item) {
                    const int baseX = static_cast<int>(item.get_group(1)) * Workgroup;
                    const int baseY = static_cast<int>(item.get_group(0)) * Workgroup;
                    const float scaleX = static_cast<float>(params.inputWidth) / static_cast<float>(params.outputWidth);
                    const float scaleY = static_cast<float>(params.inputHeight) / static_cast<float>(params.outputHeight);
                    const int originX = static_cast<int>(sycl::floor((static_cast<float>(baseX) + 0.5f) * scaleX - 0.5f - params.jitterX)) - 1;
                    const int originY = static_cast<int>(sycl::floor((static_cast<float>(baseY) + 0.5f) * scaleY - 0.5f - params.jitterY)) - 1;

                    const int localLinear = static_cast<int>(item.get_local_id(0)) * Workgroup +
                                            static_cast<int>(item.get_local_id(1));
                    constexpr int TilePixels = Tile * Tile;
                    for (int linear = localLinear; linear < TilePixels; linear += Workgroup * Workgroup) {
                        const int tx = linear % Tile;
                        const int ty = linear / Tile;
                        const int sx = sycl::clamp(originX + tx, 0, params.inputWidth - 1);
                        const int sy = sycl::clamp(originY + ty, 0, params.inputHeight - 1);
                        const std::size_t source = (static_cast<std::size_t>(sy) * params.inputWidth + sx) * 4;
                        const std::size_t target = static_cast<std::size_t>(linear) * 4;
                        for (int channel = 0; channel < 4; ++channel) tile[target + channel] = currentRgba[source + channel];
                    }
                    item.barrier(sycl::access::fence_space::local_space);

                    const int outX = static_cast<int>(item.get_global_id(1));
                    const int outY = static_cast<int>(item.get_global_id(0));
                    if (outX >= params.outputWidth || outY >= params.outputHeight) return;
                    const auto sampleLocal = [=](float x, float y, int channel) {
                        const float lx = sycl::clamp(x - static_cast<float>(originX), 0.0f, static_cast<float>(Tile - 1));
                        const float ly = sycl::clamp(y - static_cast<float>(originY), 0.0f, static_cast<float>(Tile - 1));
                        const int x0 = static_cast<int>(sycl::floor(lx));
                        const int y0 = static_cast<int>(sycl::floor(ly));
                        const int x1 = sycl::min(x0 + 1, Tile - 1);
                        const int y1 = sycl::min(y0 + 1, Tile - 1);
                        const float tx = lx - static_cast<float>(x0);
                        const float ty = ly - static_cast<float>(y0);
                        const auto at = [&](int px, int py) { return tile[(static_cast<std::size_t>(py * Tile + px) * 4) + channel]; };
                        const float a = at(x0, y0), b = at(x1, y0), c = at(x0, y1), d = at(x1, y1);
                        return (a + (b - a) * tx) * (1.0f - ty) + (c + (d - c) * tx) * ty;
                    };
                    processTemporalPixel(historyRgba, motionX, motionY, currentDepth, historyDepth, reactiveMask,
                        historyConfidence, historyVariance, outputRgba, outputConfidence, outputVariance,
                        params, outX, outY, sampleLocal);
                });
            });
        } else {
            // CPU fallback: independent linear work-items, no local_accessor or work-group barriers.
            token->event = token->queue.submit([=](sycl::handler& handler) {
                handler.parallel_for(sycl::range<1>(outputPixels), [=](sycl::id<1> id) {
                    const int outX = static_cast<int>(id[0] % static_cast<std::size_t>(params.outputWidth));
                    const int outY = static_cast<int>(id[0] / static_cast<std::size_t>(params.outputWidth));
                    const auto sampleLinear = [=](float x, float y, int channel) {
                        return sampleChannel(currentRgba, params.inputWidth, params.inputHeight, x, y, channel);
                    };
                    processTemporalPixel(historyRgba, motionX, motionY, currentDepth, historyDepth, reactiveMask,
                        historyConfidence, historyVariance, outputRgba, outputConfidence, outputVariance,
                        params, outX, outY, sampleLinear);
                });
            });
        }
        return token.release();
    } catch (...) {
        return nullptr;
    }
}

// Compatibility entry point retained for existing experimental callers.
IrrCrySyclEvent* irrcry_sycl_temporal_blend(const float* current,
                                            const float* history,
                                            const float* reactive,
                                            float* output,
                                            std::size_t pixelCount,
                                            float historyWeight) {
    if (pixelCount != 0 && (!current || !output)) return nullptr;
    try {
        configureSubmissionModeBeforeFirstQueue();
        auto token = std::make_unique<IrrCrySyclEvent>(sycl::queue{sycl::default_selector_v});
        token->event = token->queue.submit([=](sycl::handler& handler) {
            handler.parallel_for(sycl::range<1>(pixelCount), [=](sycl::id<1> id) {
                const std::size_t i = id[0] * 4;
                const float mask = reactive ? clamp01(reactive[id[0]]) : 0.0f;
                const float weight = clamp01(historyWeight * (1.0f - mask));
                for (int channel = 0; channel < 3; ++channel) {
                    const float oldValue = history ? history[i + static_cast<std::size_t>(channel)] : current[i + static_cast<std::size_t>(channel)];
                    output[i + static_cast<std::size_t>(channel)] = current[i + static_cast<std::size_t>(channel)] * (1.0f - weight) + oldValue * weight;
                }
                output[i + 3] = current[i + 3];
            });
        });
        return token.release();
    } catch (...) {
        return nullptr;
    }
}

int irrcry_sycl_event_complete(IrrCrySyclEvent* token) {
    if (!token) return 1;
    try {
        return token->event.get_info<sycl::info::event::command_execution_status>() ==
                       sycl::info::event_command_status::complete
                   ? 1
                   : 0;
    } catch (...) {
        return 0;
    }
}

void irrcry_sycl_event_wait(IrrCrySyclEvent* token) {
    if (!token) return;
    try { token->event.wait(); } catch (...) {}
}

void irrcry_sycl_event_release(IrrCrySyclEvent* token) {
    // Event release must happen after irrcry_sycl_event_complete reports true.
    delete token;
}
}
