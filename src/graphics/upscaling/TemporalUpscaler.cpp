#include "graphics/upscaling/TemporalUpscaler.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

namespace irrcry::graphics::upscaling {
namespace {

bool pixelCount(int width, int height, std::size_t& count) noexcept {
    if (width <= 0 || height <= 0) return false;
    const auto w = static_cast<std::size_t>(width);
    const auto h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h) return false;
    count = w * h;
    return count <= std::numeric_limits<std::size_t>::max() / 4;
}

float clampFinite(float value, float fallback = 0.0f) noexcept {
    return std::isfinite(value) ? value : fallback;
}

float samplePlane(const std::vector<float>& plane, int width, int height,
                  float x, float y, float fallback = 0.0f) noexcept {
    std::size_t count{};
    if (!pixelCount(width, height, count) || plane.size() != count) return fallback;
    x = std::clamp(clampFinite(x), 0.0f, static_cast<float>(width - 1));
    y = std::clamp(clampFinite(y), 0.0f, static_cast<float>(height - 1));
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, width - 1);
    const int y1 = std::min(y0 + 1, height - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    const auto at = [&](int px, int py) { return plane[static_cast<std::size_t>(py) * width + px]; };
    const float a = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
    const float b = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
    return a + (b - a) * ty;
}

void sampleColor(const Image& image, float x, float y, float out[4]) noexcept {
    const float maxX = static_cast<float>(image.width - 1);
    const float maxY = static_cast<float>(image.height - 1);
    x = std::clamp(clampFinite(x), 0.0f, maxX);
    y = std::clamp(clampFinite(y), 0.0f, maxY);
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, image.width - 1);
    const int y1 = std::min(y0 + 1, image.height - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    for (int c = 0; c < 4; ++c) {
        const auto at = [&](int px, int py) {
            return image.rgba[(static_cast<std::size_t>(py) * image.width + px) * 4 + c];
        };
        const float a = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
        const float b = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
        out[c] = a + (b - a) * ty;
    }
}

} // namespace

bool Image::valid() const noexcept {
    std::size_t count{};
    return pixelCount(width, height, count) && rgba.size() == count * 4;
}

float internalScale(Quality quality) noexcept {
    switch (quality) {
        case Quality::Quality67: return 0.67f;
        case Quality::Balanced59: return 0.59f;
        case Quality::Performance50: return 0.50f;
    }
    return 0.67f;
}

float halton(std::uint32_t index, std::uint32_t base) noexcept {
    if (base < 2) return 0.0f;
    float factor = 1.0f;
    float result = 0.0f;
    while (index != 0) {
        factor /= static_cast<float>(base);
        result += factor * static_cast<float>(index % base);
        index /= base;
    }
    return result;
}

Image sharpenEdgeAware(const Image& image, float strength, float edgeThreshold) {
    if (!image.valid() || image.width < 3 || image.height < 3 || strength <= 0.0f)
        return image;
    Image out = image;
    const int width = image.width;
    const int height = image.height;
    auto luma = [&](int x, int y) {
        const std::size_t at = (static_cast<std::size_t>(y) * width + x) * 4;
        return 0.2126f * image.rgba[at] + 0.7152f * image.rgba[at + 1] + 0.0722f * image.rgba[at + 2];
    };
    for (int y = 1; y + 1 < height; ++y) {
        for (int x = 1; x + 1 < width; ++x) {
            const float center = luma(x, y);
            const float left = luma(x - 1, y), right = luma(x + 1, y);
            const float up = luma(x, y - 1), down = luma(x, y + 1);
            // Hard edge in any direction -> skip (avoids halos and ringing).
            if (std::abs(center - left) > edgeThreshold || std::abs(center - right) > edgeThreshold ||
                std::abs(center - up) > edgeThreshold || std::abs(center - down) > edgeThreshold)
                continue;
            const float neighbourhood = (left + right + up + down) * 0.25f;
            const float detail = center - neighbourhood;
            const std::size_t at = (static_cast<std::size_t>(y) * width + x) * 4;
            for (int channel = 0; channel < 3; ++channel)
                out.rgba[at + channel] = image.rgba[at + channel] + strength * detail;
        }
    }
    return out;
}

Image CpuTemporalUpscaler::process(const FrameInputs& inputs, float historyBlend, float sharpenStrength) {
    if (!inputs.color.valid()) return {};

    const int sourceWidth = inputs.color.width;
    const int sourceHeight = inputs.color.height;
    const int outputWidth = inputs.outputWidth > 0 ? inputs.outputWidth : sourceWidth;
    const int outputHeight = inputs.outputHeight > 0 ? inputs.outputHeight : sourceHeight;
    std::size_t outputPixels{};
    if (!pixelCount(outputWidth, outputHeight, outputPixels)) return {};

    const std::size_t sourcePixels = static_cast<std::size_t>(sourceWidth) * sourceHeight;
    const bool depthAtSource = inputs.depth.size() == sourcePixels;
    const bool depthAtOutput = inputs.depth.size() == outputPixels;
    const bool motionAtSource = inputs.motionX.size() == sourcePixels && inputs.motionY.size() == sourcePixels;
    const bool motionAtOutput = inputs.motionX.size() == outputPixels && inputs.motionY.size() == outputPixels;
    const bool reactiveAtSource = inputs.reactive.size() == sourcePixels;
    const bool reactiveAtOutput = inputs.reactive.size() == outputPixels;

    Image output;
    output.width = outputWidth;
    output.height = outputHeight;
    output.rgba.resize(outputPixels * 4);

    historyBlend = std::clamp(clampFinite(historyBlend), 0.0f, 0.98f);
    const bool historyValid = m_history.valid() && m_history.width == outputWidth &&
                              m_history.height == outputHeight;
    if (!historyValid) historyBlend = 0.0f;
    const bool historyDepthValid = m_historyDepth.size() == outputPixels;
    const bool historyConfidenceValid = m_historyConfidence.size() == outputPixels && m_confidenceVariance.size() == outputPixels;
    std::vector<float> nextDepth(depthAtSource || depthAtOutput ? outputPixels : 0);
    std::vector<float> nextConfidence(outputPixels, 0.0f);
    std::vector<float> nextVariance(outputPixels, 1.0f);

    const auto sourceCoordinate = [&](int ox, int oy) {
        const float sx = (static_cast<float>(ox) + 0.5f) *
                             static_cast<float>(sourceWidth) / static_cast<float>(outputWidth) -
                         0.5f - inputs.jitterX;
        const float sy = (static_cast<float>(oy) + 0.5f) *
                             static_cast<float>(sourceHeight) / static_cast<float>(outputHeight) -
                         0.5f - inputs.jitterY;
        return std::pair{sx, sy};
    };

    for (int oy = 0; oy < outputHeight; ++oy) {
        for (int ox = 0; ox < outputWidth; ++ox) {
            const std::size_t pixel = static_cast<std::size_t>(oy) * outputWidth + ox;
            const auto [sx, sy] = sourceCoordinate(ox, oy);
            float current[4]{};
            sampleColor(inputs.color, sx, sy, current);

            float motionX = 0.0f;
            float motionY = 0.0f;
            if (motionAtOutput) {
                motionX = samplePlane(inputs.motionX, outputWidth, outputHeight,
                                      static_cast<float>(ox), static_cast<float>(oy));
                motionY = samplePlane(inputs.motionY, outputWidth, outputHeight,
                                      static_cast<float>(ox), static_cast<float>(oy));
            } else if (motionAtSource) {
                motionX = samplePlane(inputs.motionX, sourceWidth, sourceHeight, sx, sy);
                motionY = samplePlane(inputs.motionY, sourceWidth, sourceHeight, sx, sy);
                if (!inputs.motionInOutputPixels) {
                    motionX *= static_cast<float>(outputWidth) / static_cast<float>(sourceWidth);
                    motionY *= static_cast<float>(outputHeight) / static_cast<float>(sourceHeight);
                }
            }

            float reactive = 0.0f;
            if (reactiveAtOutput) {
                reactive = samplePlane(inputs.reactive, outputWidth, outputHeight,
                                       static_cast<float>(ox), static_cast<float>(oy));
            } else if (reactiveAtSource) {
                reactive = samplePlane(inputs.reactive, sourceWidth, sourceHeight, sx, sy);
            }
            reactive = std::clamp(clampFinite(reactive), 0.0f, 1.0f);

            float currentDepth = 0.0f;
            bool currentDepthValid = false;
            if (depthAtOutput) {
                currentDepth = samplePlane(inputs.depth, outputWidth, outputHeight,
                                           static_cast<float>(ox), static_cast<float>(oy));
                currentDepthValid = true;
            } else if (depthAtSource) {
                currentDepth = samplePlane(inputs.depth, sourceWidth, sourceHeight, sx, sy);
                currentDepthValid = true;
            }
            if (!nextDepth.empty()) nextDepth[pixel] = currentDepth;

            float historyWeight = historyBlend * (1.0f - reactive);
            const float historyXUnclamped = static_cast<float>(ox) - clampFinite(motionX);
            const float historyYUnclamped = static_cast<float>(oy) - clampFinite(motionY);
            const bool historyInBounds = historyXUnclamped >= 0.0f && historyYUnclamped >= 0.0f &&
                historyXUnclamped <= static_cast<float>(outputWidth - 1) &&
                historyYUnclamped <= static_cast<float>(outputHeight - 1);
            if (!historyInBounds) historyWeight = 0.0f;
            const float historyX = std::clamp(historyXUnclamped, 0.0f, static_cast<float>(outputWidth - 1));
            const float historyY = std::clamp(historyYUnclamped, 0.0f, static_cast<float>(outputHeight - 1));
            bool disoccluded = !historyInBounds;
            float depthError = 0.0f;
            if (historyWeight > 0.0f && currentDepthValid && historyDepthValid) {
                const float oldDepth = samplePlane(m_historyDepth, outputWidth, outputHeight,
                                                   historyX, historyY);
                const float threshold = std::max(0.001f, std::abs(currentDepth) * 0.02f);
                if (!std::isfinite(currentDepth) || !std::isfinite(oldDepth)) {
                    disoccluded = true;
                } else {
                    depthError = std::abs(currentDepth - oldDepth) / threshold;
                    if (depthError > 1.0f) disoccluded = true;
                }
            }
            // Scalar Kalman-like confidence: motion/depth/reactive measurements lower
            // observation quality; covariance controls how quickly history confidence
            // adapts. Disocclusion is a hard reset rather than a slow fade.
            const float motionMagnitude = std::sqrt(clampFinite(motionX) * clampFinite(motionX) +
                                                    clampFinite(motionY) * clampFinite(motionY));
            float measurement = (1.0f - reactive) * std::exp(-motionMagnitude * 0.035f);
            if (currentDepthValid && historyDepthValid) measurement *= std::exp(-std::min(depthError, 8.0f) * 0.35f);
            measurement = std::clamp(clampFinite(measurement), 0.0f, 1.0f);
            const float priorConfidence = historyConfidenceValid && historyValid
                ? samplePlane(m_historyConfidence, outputWidth, outputHeight, historyX, historyY) : 0.0f;
            const float priorVariance = historyConfidenceValid && historyValid
                ? std::max(0.0001f, samplePlane(m_confidenceVariance, outputWidth, outputHeight, historyX, historyY)) : 1.0f;
            const float predictedVariance = std::min(1.0f, priorVariance + 0.02f);
            const float measurementNoise = 0.02f + 0.48f * (1.0f - measurement);
            const float kalmanGain = predictedVariance / (predictedVariance + measurementNoise);
            float confidence = priorConfidence + kalmanGain * (measurement - priorConfidence);
            float variance = (1.0f - kalmanGain) * predictedVariance;
            if (!historyValid) { confidence = measurement; variance = 0.05f; }
            if (disoccluded) { confidence = 0.0f; variance = 1.0f; historyWeight = 0.0f; }
            nextConfidence[pixel] = std::clamp(clampFinite(confidence), 0.0f, 1.0f);
            nextVariance[pixel] = std::clamp(clampFinite(variance, 1.0f), 0.0001f, 1.0f);
            historyWeight *= nextConfidence[pixel];

            float result[4] = {current[0], current[1], current[2], current[3]};
            if (historyWeight > 0.0f && historyValid) {
                float previous[4]{};
                sampleColor(m_history, historyX, historyY, previous);
                for (int channel = 0; channel < 3; ++channel) {
                    float minValue = std::numeric_limits<float>::max();
                    float maxValue = std::numeric_limits<float>::lowest();
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = std::clamp(ox + dx, 0, outputWidth - 1);
                            const int ny = std::clamp(oy + dy, 0, outputHeight - 1);
                            const auto [nsx, nsy] = sourceCoordinate(nx, ny);
                            float neighbor[4]{};
                            sampleColor(inputs.color, nsx, nsy, neighbor);
                            minValue = std::min(minValue, neighbor[channel]);
                            maxValue = std::max(maxValue, neighbor[channel]);
                        }
                    }
                    const float clampedHistory = std::clamp(previous[channel], minValue, maxValue);
                    result[channel] = current[channel] * (1.0f - historyWeight) +
                                      clampedHistory * historyWeight;
                }
            }

            const std::size_t base = pixel * 4;
            output.rgba[base] = result[0];
            output.rgba[base + 1] = result[1];
            output.rgba[base + 2] = result[2];
            output.rgba[base + 3] = current[3];
        }
    }

    m_history = output;
    m_historyDepth = std::move(nextDepth);
    m_historyConfidence = std::move(nextConfidence);
    m_confidenceVariance = std::move(nextVariance);
    return sharpenStrength > 0.0f ? sharpenEdgeAware(output, sharpenStrength) : output;
}

void CpuTemporalUpscaler::reset() {
    m_history = {};
    m_historyDepth.clear();
    m_historyConfidence.clear();
    m_confidenceVariance.clear();
}

BudgetGuard::BudgetGuard(float targetMs)
    : m_target(std::isfinite(targetMs) && targetMs > 0.0f ? targetMs : 2.5f) {}

float BudgetGuard::update(float passMs) noexcept {
    if (!std::isfinite(passMs) || passMs < 0.0f || passMs > m_target) {
        ++m_overBudget;
        m_underBudget = 0;
        m_scale = std::max(0.50f, m_scale - 0.04f);
        if (m_overBudget >= 3) m_fallback = true;
    } else {
        m_overBudget = std::max(0, m_overBudget - 1);
        ++m_underBudget;
        if (m_underBudget >= 8) {
            m_fallback = false;
            m_scale = std::min(0.67f, m_scale + 0.01f);
        }
    }
    return m_scale;
}

void BudgetGuard::reset() noexcept {
    m_scale = 0.67f;
    m_overBudget = 0;
    m_underBudget = 0;
    m_fallback = false;
}

AsyncTemporalUpscaler::AsyncTemporalUpscaler(std::size_t queueDepth)
    : m_queueDepth(std::clamp<std::size_t>(queueDepth, 1, 8)),
      m_worker([this] { workerLoop(); }) {}

AsyncTemporalUpscaler::~AsyncTemporalUpscaler() {
    {
        std::lock_guard lock(m_mutex);
        m_stopping = true;
        for (auto& job : m_jobs) {
            try { job.promise.set_value({}); } catch (...) {}
        }
        m_jobs.clear();
    }
    m_cv.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

bool AsyncTemporalUpscaler::trySubmit(FrameInputs inputs, float blend, std::future<Image>& result) {
    Job job;
    job.inputs = std::move(inputs);
    job.blend = blend;
    result = job.promise.get_future();
    {
        std::lock_guard lock(m_mutex);
        if (m_stopping || m_jobs.size() >= m_queueDepth) {
            try { job.promise.set_value({}); } catch (...) {}
            return false;
        }
        m_jobs.push_back(std::move(job));
    }
    m_cv.notify_one();
    return true;
}

std::future<Image> AsyncTemporalUpscaler::submit(FrameInputs inputs, float blend) {
    std::future<Image> result;
    (void)trySubmit(std::move(inputs), blend, result);
    return result;
}

void AsyncTemporalUpscaler::reset() {
    std::lock_guard lock(m_mutex);
    m_resetRequested = true;
    m_cv.notify_one();
}

std::size_t AsyncTemporalUpscaler::queued() const noexcept {
    std::lock_guard lock(m_mutex);
    return m_jobs.size();
}

void AsyncTemporalUpscaler::workerLoop() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(m_mutex);
            m_cv.wait(lock, [&] { return m_stopping || m_resetRequested || !m_jobs.empty(); });
            if (m_stopping) return;
            if (m_resetRequested) {
                m_cpu.reset();
                m_resetRequested = false;
            }
            if (m_jobs.empty()) continue;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
        }
        try {
            job.promise.set_value(m_cpu.process(job.inputs, job.blend));
        } catch (...) {
            try { job.promise.set_value({}); } catch (...) {}
        }
    }
}

GlSyclFrameRing::GlSyclFrameRing(IGlSyclInteropAdapter& adapter, unsigned slotCount)
    : m_adapter(adapter), m_slots(std::clamp(slotCount, 2u, 8u)) {}

bool GlSyclFrameRing::beginFrame(std::uint64_t fence) {
    const unsigned start = m_slot;
    for (unsigned attempt = 0; attempt < m_slots.size(); ++attempt) {
        const unsigned candidate = (start + attempt) % static_cast<unsigned>(m_slots.size());
        auto& slot = m_slots[candidate];
        if (slot.active) continue;
        if (slot.submitted && slot.event != 0 && !m_adapter.ready(slot.event)) continue;
        if (slot.submitted) {
            // Slot is now safely reusable; adapter has completed its last task.
            slot.event = 0;
            slot.submitted = false;
        }
        std::uint64_t event = 0;
        if (!m_adapter.acquire(candidate, fence, event)) continue;
        slot.event = event;
        slot.active = true;
        m_slot = candidate;
        return true;
    }
    return false;
}

bool GlSyclFrameRing::endCompute() {
    if (m_slot >= m_slots.size()) return false;
    auto& slot = m_slots[m_slot];
    if (!slot.active) return false;
    const bool ok = m_adapter.release(m_slot, slot.event);
    slot.active = false;
    slot.submitted = ok && slot.event != 0;
    if (!ok) {
        m_adapter.cancel(m_slot);
        slot.event = 0;
    }
    m_lastSubmitted = m_slot;
    m_slot = (m_slot + 1) % static_cast<unsigned>(m_slots.size());
    return ok;
}

bool GlSyclFrameRing::computeReady() const {
    return slotReady(m_lastSubmitted);
}

bool GlSyclFrameRing::slotReady(unsigned slotIndex) const {
    if (slotIndex >= m_slots.size()) return false;
    const auto& slot = m_slots[slotIndex];
    return slot.submitted && slot.event != 0 && m_adapter.ready(slot.event);
}

void GlSyclFrameRing::reset() noexcept {
    for (unsigned i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].active || m_slots[i].submitted) m_adapter.cancel(i);
        m_slots[i] = {};
    }
    m_slot = 0;
    m_lastSubmitted = 0;
}

} // namespace irrcry::graphics::upscaling
