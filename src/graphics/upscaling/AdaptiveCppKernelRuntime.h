#pragma once
#include "graphics/upscaling/AdaptiveCppTemporalKernelApi.h"
#include "graphics/upscaling/AdaptiveCppRuntimeConfig.h"
#include <filesystem>
#include <string>
#include <unordered_set>

namespace irrcry::graphics::upscaling {

struct AdaptiveCppFrameBuffers {
    const float* currentRgba{};
    const float* historyRgba{};
    const float* motionX{};
    const float* motionY{};
    const float* currentDepth{};
    const float* historyDepth{};
    const float* reactiveMask{};
    const float* historyConfidence{};
    const float* historyVariance{};
    float* outputRgba{};
    float* outputConfidence{};
    float* outputVariance{};
};

/** Dynamic loader for the optional AdaptiveCpp library. The runtime scheduler is
 * configured before dlopen/LoadLibrary so the first SYCL runtime initialization
 * sees ACPP_RT_SCHEDULER=direct (unless the user explicitly set another value).
 */
class AdaptiveCppKernelRuntime final {
public:
    AdaptiveCppKernelRuntime() = default;
    ~AdaptiveCppKernelRuntime();
    AdaptiveCppKernelRuntime(const AdaptiveCppKernelRuntime&) = delete;
    AdaptiveCppKernelRuntime& operator=(const AdaptiveCppKernelRuntime&) = delete;

    bool load(const std::filesystem::path& library,
              AdaptiveCppRuntimeConfig config = {}, std::string* error = nullptr);
    void unload() noexcept;
    [[nodiscard]] bool loaded() const noexcept { return library_ != nullptr; }
    [[nodiscard]] IrrCrySyclEvent* dispatch(const AdaptiveCppFrameBuffers& buffers,
                                             IrrCrySyclTemporalParams params) noexcept;
    [[nodiscard]] bool eventReady(IrrCrySyclEvent* event) const noexcept;
    void releaseEvent(IrrCrySyclEvent* event) noexcept;
private:
    using UpscaleFn = decltype(&irrcry_sycl_temporal_upscale);
    using CompleteFn = decltype(&irrcry_sycl_event_complete);
    using WaitFn = decltype(&irrcry_sycl_event_wait);
    using ReleaseFn = decltype(&irrcry_sycl_event_release);
    void* library_{};
    UpscaleFn upscale_{};
    CompleteFn complete_{};
    WaitFn wait_{};
    ReleaseFn release_{};
    std::unordered_set<IrrCrySyclEvent*> events_;
};

} // namespace irrcry::graphics::upscaling
