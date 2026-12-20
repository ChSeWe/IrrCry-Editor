#pragma once
#include "graphics/upscaling/GlPboInterop.h"
#include <array>
#include <cstdint>
#include <functional>
#include <string>

namespace irrcry::graphics::upscaling {

struct TemporalDispatchParams {
    int width{}; int height{};
    float historyWeight{0.88f};
    float jitterX{}; float jitterY{};
};

/** Backend adapter maps the registered GL PBO and enqueues the AdaptiveCpp kernel.
 * acquire()/release() must use asynchronous native operations and never call glFinish(). */
class IGlSyclKernelInteropAdapter : public IGlSyclBufferInteropAdapter {
public:
    virtual bool enqueueTemporalUpscale(unsigned slot,const TemporalDispatchParams& params,
                                        std::string* error=nullptr)=0;
};

struct ZcrSfpCallbacks {
    std::function<void(std::uint32_t pbo,std::uint64_t sourceFrame)> presentUpscaled;
    std::function<void(std::uint64_t sourceFrame)> presentOpenGlFallback;
};
struct ZcrSfpFrameResult {
    bool computeSubmitted{};
    bool upscaledDisplayed{};
    bool fallbackDisplayed{};
    int displayedSlot{-1};
    int submittedSlot{-1};
};

/** Three-slot zero-copy ring. It displays frame N-2 if its SYCL event is ready;
 * otherwise it immediately invokes the GL fallback. All readiness checks are polls. */
class ZcrSfpPipeline final {
public:
    ZcrSfpPipeline(OpenGlBufferApi gl,IGlSyclKernelInteropAdapter& adapter,ZcrSfpCallbacks callbacks={});
    bool initialize(std::size_t bytesPerSlot,std::string* error=nullptr);
    ZcrSfpFrameResult processFrame(std::uint64_t frame,std::uint64_t glFence,
                                   const TemporalDispatchParams& params);
    void shutdown() noexcept;
    [[nodiscard]] std::uint32_t buffer(unsigned slot) const noexcept;
private:
    GlPboInteropRing ring_;
    IGlSyclKernelInteropAdapter& adapter_;
    ZcrSfpCallbacks callbacks_;
    std::array<std::uint64_t,3> frameForSlot_{};
    std::array<bool,3> hasFrame_{};
    bool initialized_{};
};
}
