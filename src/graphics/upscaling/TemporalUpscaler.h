#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

namespace irrcry::graphics::upscaling {

struct Image {
    int width{};
    int height{};
    std::vector<float> rgba;
    [[nodiscard]] bool valid() const noexcept;
};

struct FrameInputs {
    Image color;                         // Current frame at internal/render resolution.
    int outputWidth{};                   // 0 = source width.
    int outputHeight{};                  // 0 = source height.
    std::vector<float> depth;            // Source- or output-resolution linearized depth.
    std::vector<float> motionX;          // Output-pixel displacement, unless motionInOutputPixels=false.
    std::vector<float> motionY;
    std::vector<float> reactive;         // 0 = stable, 1 = reject history.
    float jitterX{};                     // Current-frame jitter in source pixels.
    float jitterY{};
    bool motionInOutputPixels{true};
};

enum class Quality { Quality67, Balanced59, Performance50 };
float internalScale(Quality) noexcept;
float halton(std::uint32_t index, std::uint32_t base) noexcept;

/**
 * Edge-aware sharpening pass over an RGBA float image: lifts local contrast
 * where the neighbourhood is smooth but keeps hard contrast edges (luma delta
 * above edgeThreshold) untouched, avoiding halo artefacts. strength 0 disables
 * the pass. Returns the input image unchanged when it is invalid.
 */
[[nodiscard]] Image sharpenEdgeAware(const Image& image, float strength = 0.35f,
                                     float edgeThreshold = 0.12f);

class CpuTemporalUpscaler {
public:
    Image process(const FrameInputs& inputs, float historyBlend = 0.88f,
                  float sharpenStrength = 0.0f);
    void reset();
    [[nodiscard]] int historyWidth() const noexcept { return m_history.width; }
    [[nodiscard]] int historyHeight() const noexcept { return m_history.height; }
private:
    Image m_history;
    std::vector<float> m_historyDepth;
    std::vector<float> m_historyConfidence;
    std::vector<float> m_confidenceVariance;
};

class BudgetGuard {
public:
    explicit BudgetGuard(float targetMs = 2.5f);
    float update(float passMs) noexcept;
    void reset() noexcept;
    [[nodiscard]] float scale() const noexcept { return m_scale; }
    [[nodiscard]] bool fallback() const noexcept { return m_fallback; }
    [[nodiscard]] float targetMs() const noexcept { return m_target; }
private:
    float m_target;
    float m_scale{0.67f};
    int m_overBudget{};
    int m_underBudget{};
    bool m_fallback{};
};

// A persistent, bounded worker. submit() never waits for GPU work or starts a
// new OS thread per frame. When the small queue is full, the request resolves
// to an invalid image; callers that want explicit back-pressure can use
// trySubmit() and keep their current OpenGL result for that frame.
class AsyncTemporalUpscaler {
public:
    explicit AsyncTemporalUpscaler(std::size_t queueDepth = 2);
    ~AsyncTemporalUpscaler();
    AsyncTemporalUpscaler(const AsyncTemporalUpscaler&) = delete;
    AsyncTemporalUpscaler& operator=(const AsyncTemporalUpscaler&) = delete;

    std::future<Image> submit(FrameInputs inputs, float blend = 0.88f);
    bool trySubmit(FrameInputs inputs, float blend, std::future<Image>& result);
    void reset();
    [[nodiscard]] std::size_t queued() const noexcept;
private:
    struct Job {
        FrameInputs inputs;
        float blend{};
        std::promise<Image> promise;
    };
    void workerLoop();

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<Job> m_jobs;
    CpuTemporalUpscaler m_cpu;
    std::size_t m_queueDepth{2};
    bool m_resetRequested{};
    bool m_stopping{};
    std::thread m_worker;
};

// The engine owns no backend-specific SYCL/CUDA headers. A concrete
// platform adapter is responsible for registering GL buffers, importing native
// handles, and mapping/unmapping on the selected AdaptiveCpp backend.
class IGlSyclInteropAdapter {
public:
    virtual ~IGlSyclInteropAdapter() = default;
    virtual bool acquire(unsigned slot, std::uint64_t glFence, std::uint64_t& event) = 0;
    virtual bool release(unsigned slot, std::uint64_t& event) = 0;
    virtual bool ready(std::uint64_t event) = 0;
    virtual void cancel(unsigned slot) noexcept { (void)slot; }
};

class GlSyclFrameRing {
public:
    explicit GlSyclFrameRing(IGlSyclInteropAdapter& adapter, unsigned slotCount = 3);
    bool beginFrame(std::uint64_t fence);
    bool endCompute();
    bool computeReady() const;
    bool slotReady(unsigned slot) const;
    unsigned currentSlot() const noexcept { return m_slot; }
    unsigned slotCount() const noexcept { return static_cast<unsigned>(m_slots.size()); }
    void reset() noexcept;
private:
    struct Slot { std::uint64_t event{}; bool active{}; bool submitted{}; };
    IGlSyclInteropAdapter& m_adapter;
    std::vector<Slot> m_slots;
    unsigned m_slot{};
    unsigned m_lastSubmitted{};
};

} // namespace irrcry::graphics::upscaling
