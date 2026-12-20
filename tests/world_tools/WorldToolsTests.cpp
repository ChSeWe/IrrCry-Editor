#include "world_tools/WorldAuthoring.h"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace irrcry::worldtools;

int main() {
    HeightField terrain;
    assert(terrain.reset(16, 16, 0.0f));
    assert(terrain.applyBrush(8.0f, 8.0f, 4.0f, 4.0f, 0.25f, TerrainBrush::Raise));
    assert(terrain.sample(8, 8) > terrain.sample(0, 0));
    assert(terrain.applyBrush(8.0f, 8.0f, 3.0f, 1.0f, 0.25f, TerrainBrush::PaintLayer, 0.0f, 4));
    assert(terrain.layer(8, 8) == 4);
    assert(terrain.applyBrush(8.0f, 8.0f, 4.0f, 1.0f, 0.1f, TerrainBrush::Flatten, 1.0f));

    ScatterSettings settings;
    settings.radius = 30.0f;
    settings.minimumSpacing = 1.25f;
    settings.seed = 123456u;
    settings.maximumAttemptsPerInstance = 48;
    const auto slope = [](float, float) { return 12.0f; };
    const auto mask = [](float x, float z) { return (x + z) > -100.0f ? 1.0f : 0.0f; };
    const auto a = scatterFoliage({}, 80, settings, slope, mask);
    const auto b = scatterFoliage({}, 80, settings, slope, mask);
    assert(!a.empty() && a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        assert(std::abs(a[i].position.x - b[i].position.x) < 1e-6f);
        assert(std::abs(a[i].position.z - b[i].position.z) < 1e-6f);
        assert(a[i].uniformScale >= settings.minimumScale && a[i].uniformScale <= settings.maximumScale);
    }

    std::vector<SplineControlPoint> spline{
        {{0, 0, 0}, {0, 0, 0}, {3, 0, 0}},
        {{10, 0, 0}, {-3, 0, 0}, {0, 0, 0}}
    };
    const auto samples = sampleBezierSpline(spline, 1.0f);
    assert(samples.size() >= 10);
    assert(std::abs(samples.front().position.x) < 0.01f);
    assert(std::abs(samples.back().position.x - 10.0f) < 0.01f);

    std::vector<DecalInstance> decals{
        {1, "rock", {0, 0, 1}, {0, 1, 0}, {1, 1}, 0, 20},
        {2, "rock", {0, 0, 2}, {0, 1, 0}, {1, 1}, 0, 20},
        {3, "mud", {0, 0, 100}, {0, 1, 0}, {1, 1}, 0, 10}
    };
    const auto batches = batchVisibleDecals(decals, {});
    assert(batches.size() == 1 && batches.front().decalIds.size() == 2);

    WorldRebuildQueue queue(8);
    assert(queue.markDirty({{1, 2}, true, false, false}));
    assert(queue.markDirty({{1, 2}, false, true, true}));
    assert(queue.pending() == 1);
    const auto dirty = queue.drain(8);
    assert(dirty.size() == 1 && dirty.front().rebuildHlod && dirty.front().rebuildStreaming && dirty.front().rebuildNavigation);
    assert(queue.markRectangle({0, 0}, {1, 1}, true) == 4);
    assert(queue.pending() == 4);

    std::cout << "Terrain brushes, deterministic scatter, splines, decals and rebuild invalidation passed\n";
    return 0;
}
