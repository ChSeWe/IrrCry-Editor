#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

namespace irrcry::runtime {

struct ProfileStats final {
    std::size_t samples{0};
    double lastMs{0.0};
    double averageMs{0.0};
    double p50Ms{0.0};
    double p95Ms{0.0};
    double p99Ms{0.0};
};

struct FrameTimingStats final {
    std::size_t samples{0};
    double lastMs{0.0};
    double averageMs{0.0};
    double p50Ms{0.0};
    double p95Ms{0.0};
    double p99Ms{0.0};
    double onePercentLowFps{0.0};
    double averageFps{0.0};
};

class Profiler final {
public:
    /** Shared low-overhead runtime profiler used by core subsystems and the editor. */
    [[nodiscard]] static Profiler& global() noexcept;

    class Scope final {
    public:
        Scope(Profiler& profiler, std::string name);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
        Scope(Scope&& other) noexcept;
    private:
        Profiler* m_profiler{nullptr};
        std::string m_name;
        std::chrono::steady_clock::time_point m_start;
    };

    void record(std::string name, double elapsedMs);
    [[nodiscard]] ProfileStats stats(const std::string& name) const;
    /** Record a complete CPU frame duration in milliseconds for P50/P95/P99 and 1%-low reporting. */
    void recordFrameTime(double elapsedMs);
    [[nodiscard]] FrameTimingStats frameStats() const;
    void reset(const std::string& name);
    void resetAll();

private:
    friend class Scope;
    mutable std::mutex m_mutex;
    std::unordered_map<std::string,std::deque<double>> m_samples;
    std::unordered_map<std::string,double> m_last;
    std::deque<double> m_frameSamples;
    double m_lastFrameMs{};
    static constexpr std::size_t MaxSamples = 512;
};

} // namespace irrcry::runtime
