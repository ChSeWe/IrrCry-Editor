#include "runtime/Profiler.h"

#ifndef IRCRY_PROFILER_ENABLED
#define IRCRY_PROFILER_ENABLED 1
#endif

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace irrcry::runtime {


Profiler& Profiler::global() noexcept {
    static Profiler instance;
    return instance;
}
Profiler::Scope::Scope(Profiler& profiler, std::string name) {
#if IRCRY_PROFILER_ENABLED
    m_profiler = &profiler;
    m_name = std::move(name);
    m_start = std::chrono::steady_clock::now();
#else
    (void)profiler;
    (void)name;
#endif
}
Profiler::Scope::~Scope() {
#if IRCRY_PROFILER_ENABLED
    if (m_profiler) {
        const auto end = std::chrono::steady_clock::now();
        m_profiler->record(std::move(m_name), std::chrono::duration<double, std::milli>(end - m_start).count());
    }
#endif
}
Profiler::Scope::Scope(Scope&& other) noexcept:m_profiler(other.m_profiler),m_name(std::move(other.m_name)),m_start(other.m_start){other.m_profiler=nullptr;}

void Profiler::record(std::string name, double elapsedMs) {
#if IRCRY_PROFILER_ENABLED
    if (name.empty() || !std::isfinite(elapsedMs) || elapsedMs < 0.0) return;
    std::lock_guard lock(m_mutex);
    auto& samples = m_samples[name];
    samples.push_back(elapsedMs);
    if (samples.size() > MaxSamples) samples.pop_front();
    m_last[name] = elapsedMs;
#else
    (void)name; (void)elapsedMs;
#endif
}
ProfileStats Profiler::stats(const std::string& name) const {
#if IRCRY_PROFILER_ENABLED
    std::lock_guard lock(m_mutex);ProfileStats out;const auto it=m_samples.find(name);if(it==m_samples.end()||it->second.empty())return out;
    std::vector<double> sorted(it->second.begin(),it->second.end());out.samples=sorted.size();out.lastMs=m_last.at(name);out.averageMs=std::accumulate(sorted.begin(),sorted.end(),0.0)/static_cast<double>(sorted.size());
    std::sort(sorted.begin(),sorted.end());const auto quantile=[&](double q){const auto rank=static_cast<std::size_t>(std::ceil(q*static_cast<double>(sorted.size())));const auto idx=std::min(sorted.size()-1u,rank==0u?0u:rank-1u);return sorted[idx];};
    out.p50Ms=quantile(0.50);out.p95Ms=quantile(0.95);out.p99Ms=quantile(0.99);return out;
#else
    (void)name;
    return {};
#endif
}
void Profiler::recordFrameTime(double elapsedMs) {
#if IRCRY_PROFILER_ENABLED
    if (!std::isfinite(elapsedMs) || elapsedMs <= 0.0) return;
    std::lock_guard lock(m_mutex);
    m_frameSamples.push_back(elapsedMs);
    if (m_frameSamples.size() > MaxSamples) m_frameSamples.pop_front();
    m_lastFrameMs = elapsedMs;
#else
    (void)elapsedMs;
#endif
}
FrameTimingStats Profiler::frameStats() const {
#if IRCRY_PROFILER_ENABLED
    std::lock_guard lock(m_mutex);
    FrameTimingStats out;
    if (m_frameSamples.empty()) return out;
    std::vector<double> sorted(m_frameSamples.begin(), m_frameSamples.end());
    out.samples = sorted.size(); out.lastMs = m_lastFrameMs;
    out.averageMs = std::accumulate(sorted.begin(), sorted.end(), 0.0) / static_cast<double>(sorted.size());
    std::sort(sorted.begin(), sorted.end());
    const auto quantile = [&](double q) {
        const auto rank = static_cast<std::size_t>(std::ceil(q * static_cast<double>(sorted.size())));
        const auto index = std::min(sorted.size() - 1u, rank == 0u ? 0u : rank - 1u);
        return sorted[index];
    };
    out.p50Ms = quantile(0.50); out.p95Ms = quantile(0.95); out.p99Ms = quantile(0.99);
    // 1%-low is the reciprocal of the slowest 1% frame-time mean, not average FPS.
    const auto tailCount = std::max<std::size_t>(1, (sorted.size() + 99) / 100);
    const auto begin = sorted.end() - static_cast<std::ptrdiff_t>(tailCount);
    const double tailMean = std::accumulate(begin, sorted.end(), 0.0) / static_cast<double>(tailCount);
    out.onePercentLowFps = tailMean > 0.0 ? 1000.0 / tailMean : 0.0;
    out.averageFps = out.averageMs > 0.0 ? 1000.0 / out.averageMs : 0.0;
    return out;
#else
    return {};
#endif
}
void Profiler::reset(const std::string& name){std::lock_guard lock(m_mutex);m_samples.erase(name);m_last.erase(name);}
void Profiler::resetAll(){std::lock_guard lock(m_mutex);m_samples.clear();m_last.clear();m_frameSamples.clear();m_lastFrameMs=0.0;}

} // namespace irrcry::runtime
