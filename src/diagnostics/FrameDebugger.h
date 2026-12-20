#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace irrcry::diagnostics {

struct DrawCallRecord final {
    std::uint64_t objectId{};
    std::string pass;
    std::string material;
    std::string shader;
    std::string texture;
    std::uint32_t vertices{};
    std::uint32_t indices{};
    std::uint32_t instances{1};
    float cameraDepth{};
    float estimatedOverdraw{};
    bool transparent{};
    bool visible{true};
};
struct PassRecord final {
    std::string name;
    std::size_t firstDraw{};
    std::size_t drawCount{};
    double cpuMs{};
};
struct CullingCounters final {
    std::uint64_t tested{};
    std::uint64_t frustumRejected{};
    std::uint64_t occlusionRejected{};
    std::uint64_t smallFeatureRejected{};
};
struct FrameSnapshot final {
    std::uint64_t frameId{};
    double frameMs{};
    double gpuMs{};
    double uploadMs{};
    std::size_t uploadedBytes{};
    std::uint64_t triangles{};
    CullingCounters culling{};
    std::vector<PassRecord> passes;
    std::vector<DrawCallRecord> drawCalls;
};

/** Render-thread capture model; it stores metadata and never reorders Irrlicht queues. */
class FrameDebugger final {
public:
    void beginFrame(std::uint64_t frameId);
    bool beginPass(std::string name);
    bool endPass(double cpuMs);
    void recordDrawCall(DrawCallRecord draw);
    void setGpuTiming(double gpuMs) noexcept;
    void setTriangleCount(std::uint64_t triangles) noexcept;
    void setUploadBudget(double uploadMs, std::size_t bytes) noexcept;
    void setCullingCounters(CullingCounters counters) noexcept;
    [[nodiscard]] FrameSnapshot finishFrame(double frameMs);
    [[nodiscard]] FrameSnapshot lastSnapshot() const;
    /** Apply an asynchronously completed GPU timer result to its originating frame. */
    bool updateGpuTimingForFrame(std::uint64_t frameId, double gpuMs);
    [[nodiscard]] bool snapshotForFrame(std::uint64_t frameId, FrameSnapshot& output) const;
    [[nodiscard]] std::vector<std::string> performanceHints(std::size_t drawCallWarning = 2000,
                                                            double frameBudgetMs = 16.67) const;
private:
    mutable std::mutex mutex_;
    FrameSnapshot current_;
    FrameSnapshot last_;
    std::deque<FrameSnapshot> history_;
    bool inFrame_{};
    bool passOpen_{};
    static constexpr std::size_t MaxHistory = 32;
};

} // namespace irrcry::diagnostics
