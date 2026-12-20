#include "diagnostics/FrameDebugger.h"

#include <algorithm>
#include <cmath>

namespace irrcry::diagnostics {
void FrameDebugger::beginFrame(std::uint64_t id) {
    std::lock_guard lock(mutex_); current_ = {}; current_.frameId = id; inFrame_ = true; passOpen_ = false;
}
bool FrameDebugger::beginPass(std::string name) {
    std::lock_guard lock(mutex_); if (!inFrame_ || passOpen_ || name.empty()) return false;
    current_.passes.push_back({std::move(name), current_.drawCalls.size(), 0, 0.0}); passOpen_ = true; return true;
}
bool FrameDebugger::endPass(double cpuMs) {
    std::lock_guard lock(mutex_); if (!inFrame_ || !passOpen_ || current_.passes.empty() || !std::isfinite(cpuMs) || cpuMs < 0.0) return false;
    auto& pass=current_.passes.back(); pass.drawCount=current_.drawCalls.size()-pass.firstDraw; pass.cpuMs=cpuMs; passOpen_=false; return true;
}
void FrameDebugger::recordDrawCall(DrawCallRecord draw) {
    if (!draw.visible) return;
    std::lock_guard lock(mutex_); if (!inFrame_) return;
    current_.triangles += static_cast<std::uint64_t>(draw.indices / 3u) * std::max(draw.instances, 1u);
    current_.drawCalls.push_back(std::move(draw));
}
void FrameDebugger::setTriangleCount(std::uint64_t triangles) noexcept { std::lock_guard lock(mutex_); if(inFrame_) current_.triangles=triangles; }
void FrameDebugger::setGpuTiming(double ms) noexcept { if (!std::isfinite(ms)||ms<0.0)return;std::lock_guard lock(mutex_);if(inFrame_)current_.gpuMs=ms; }
void FrameDebugger::setUploadBudget(double ms,std::size_t bytes) noexcept { if(!std::isfinite(ms)||ms<0.0)return;std::lock_guard lock(mutex_);if(inFrame_){current_.uploadMs=ms;current_.uploadedBytes=bytes;} }
void FrameDebugger::setCullingCounters(CullingCounters c) noexcept { std::lock_guard lock(mutex_);if(inFrame_)current_.culling=c; }
FrameSnapshot FrameDebugger::finishFrame(double frameMs) {
    std::lock_guard lock(mutex_); if (!inFrame_) return last_;
    if (passOpen_&&!current_.passes.empty()) { auto& p=current_.passes.back();p.drawCount=current_.drawCalls.size()-p.firstDraw;passOpen_=false; }
    current_.frameMs=std::isfinite(frameMs)&&frameMs>=0.0?frameMs:0.0;
    last_=current_;
    history_.push_back(last_);
    if (history_.size() > MaxHistory) history_.pop_front();
    inFrame_=false;
    return last_;
}
FrameSnapshot FrameDebugger::lastSnapshot() const { std::lock_guard lock(mutex_);return last_; }
bool FrameDebugger::updateGpuTimingForFrame(std::uint64_t frameId, double gpuMs) {
    if (!std::isfinite(gpuMs) || gpuMs < 0.0) return false;
    std::lock_guard lock(mutex_);
    for (auto& frame : history_) {
        if (frame.frameId != frameId) continue;
        frame.gpuMs = gpuMs;
        if (last_.frameId == frameId) last_.gpuMs = gpuMs;
        return true;
    }
    if (last_.frameId == frameId) { last_.gpuMs = gpuMs; return true; }
    return false;
}
bool FrameDebugger::snapshotForFrame(std::uint64_t frameId, FrameSnapshot& output) const {
    std::lock_guard lock(mutex_);
    for (const auto& frame : history_) {
        if (frame.frameId == frameId) { output = frame; return true; }
    }
    if (last_.frameId == frameId) { output = last_; return true; }
    return false;
}
std::vector<std::string> FrameDebugger::performanceHints(std::size_t drawWarning,double budget) const {
    const auto frame=lastSnapshot();std::vector<std::string> hints;
    if(frame.frameMs>budget)hints.emplace_back("Frame exceeds the configured frame-time budget; inspect P95/P99 subsystem timings.");
    if(frame.drawCalls.size()>drawWarning)hints.emplace_back("High draw-call count: batch compatible materials, meshes and foliage instances.");
    if(frame.uploadMs>2.0)hints.emplace_back("GPU upload scheduling exceeded the 2 ms target; split oversized uploads where possible.");
    if(frame.culling.tested>0&&frame.culling.frustumRejected+frame.culling.occlusionRejected+frame.culling.smallFeatureRejected==0)
        hints.emplace_back("No objects were rejected by culling; check visibility bounds and culling setup.");
    std::size_t missingMaterial=0;for(const auto&d:frame.drawCalls)if(d.material.empty()||d.shader.empty())++missingMaterial;
    if(missingMaterial)hints.emplace_back("Some draw calls have no material or shader identifier; check fallback bindings.");
    if(frame.gpuMs>0.0&&frame.frameMs>0.0&&frame.gpuMs>frame.frameMs*0.9)
        hints.emplace_back("GPU time dominates frame time; reduce shader complexity, overdraw, shadows or resolution.");
    return hints;
}
} // namespace irrcry::diagnostics
