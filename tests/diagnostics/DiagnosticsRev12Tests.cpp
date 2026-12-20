// Rev. 12 diagnostics tests: named memory buckets with budgets and leak
// reporting, and the edge-aware sharpening pass of the upscaling fallback.
#include "core/MemoryTracker.h"
#include "graphics/upscaling/TemporalUpscaler.h"

#include <cassert>
#include <cmath>
#include <string>

using namespace irrcry;

namespace {

void testMemoryTracker() {
    auto& tracker = core::MemoryTracker::instance();
    tracker.clear();
    tracker.registerBucket("textures", 1024);
    tracker.registerBucket("physics");

    tracker.record("textures", 512);
    tracker.record("textures", 512);
    assert(!tracker.overBudget("textures"));
    tracker.record("textures", 64); // 1088 > 1024
    assert(tracker.overBudget("textures"));
    assert(tracker.totalLiveBytes() == 1088);

    tracker.record("textures", -1088);
    assert(!tracker.overBudget("textures"));

    tracker.record("physics", 100);
    tracker.record("physics", 100);
    tracker.record("physics", -250); // clamps at zero
    assert(tracker.totalLiveBytes() == 0);
    assert(tracker.report() == "OK");

    tracker.record("physics", 4096);
    const auto report = tracker.report();
    assert(report.find("physics") != std::string::npos);
    assert(report.find("4096") != std::string::npos);
    tracker.clear();
    assert(tracker.report() == "OK");
}

void testEdgeAwareSharpening() {
    // Smooth plateau: sharpening must lift the centre pixel.
    graphics::upscaling::Image smooth;
    smooth.width = 5;
    smooth.height = 5;
    smooth.rgba.assign(5 * 5 * 4, 0.5f);
    const auto sharpened = graphics::upscaling::sharpenEdgeAware(smooth, 0.5f);
    // A perfectly flat image has zero detail: nothing changes.
    for (float value : sharpened.rgba) assert(std::abs(value - 0.5f) < 1e-6f);

    // Slight detail on one pixel: the pass amplifies it ...
    graphics::upscaling::Image detailed = smooth;
    detailed.rgba[(2 * 5 + 2) * 4] = 0.55f;
    const auto lifted = graphics::upscaling::sharpenEdgeAware(detailed, 0.5f);
    assert(lifted.rgba[(2 * 5 + 2) * 4] > detailed.rgba[(2 * 5 + 2) * 4]);

    // ... but a hard contrast edge must stay untouched (no halo).
    graphics::upscaling::Image edge = smooth;
    for (int channel = 0; channel < 3; ++channel)
        edge.rgba[(2 * 5 + 2) * 4 + channel] = 1.0f; // 0.5 luma delta > default threshold
    const auto untouched = graphics::upscaling::sharpenEdgeAware(edge, 0.5f);
    assert(std::abs(untouched.rgba[(2 * 5 + 2) * 4] - 1.0f) < 1e-6f);

    // Disabled (strength 0) returns the input unchanged.
    const auto off = graphics::upscaling::sharpenEdgeAware(detailed, 0.0f);
    assert(off.rgba == detailed.rgba);
}

} // namespace

int main() {
    testMemoryTracker();
    testEdgeAwareSharpening();
    return 0;
}
