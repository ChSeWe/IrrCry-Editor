#include "diagnostics/CrashReporter.h"
#include "diagnostics/FrameDebugger.h"
#include "diagnostics/OpenGlTimestampQueries.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unordered_map>
#include <cstring>

using namespace irrcry::diagnostics;

namespace {
std::unordered_map<unsigned int, std::uint64_t> g_fakeGpuTimes;
unsigned int g_fakeNextQuery = 1;
std::uint64_t g_fakeGpuClock = 0;
bool g_fakeGpuReady = false;
int g_fakeDeleteCalls = 0;
void fakeGenQueries(int count, unsigned int* ids) {
    for (int i = 0; i < count; ++i) { ids[i] = g_fakeNextQuery++; g_fakeGpuTimes[ids[i]] = 0; }
}
void fakeDeleteQueries(int count, const unsigned int* ids) {
    ++g_fakeDeleteCalls;
    for (int i = 0; i < count; ++i) g_fakeGpuTimes.erase(ids[i]);
}
void fakeQueryCounter(unsigned int id, unsigned int) {
    g_fakeGpuClock += 1'000'000;
    g_fakeGpuTimes[id] = g_fakeGpuClock;
}
void fakeGetQueryObjectiv(unsigned int, unsigned int, int* value) { *value = g_fakeGpuReady ? 1 : 0; }
void fakeGetQueryObjectui64v(unsigned int id, unsigned int, std::uint64_t* value) { *value = g_fakeGpuTimes[id]; }
template <typename Function>
void* procAddress(Function function) { return reinterpret_cast<void*>(function); }
}

int main() {
    FrameDebugger debugger;
    debugger.beginFrame(42);
    assert(debugger.beginPass("opaque"));
    debugger.recordDrawCall({1, "opaque", "mat/stone", "shader/basic", "tex/stone", 24, 36, 1, 4.0f, 0.1f, false, true});
    debugger.recordDrawCall({2, "opaque", "mat/wood", "shader/basic", "tex/wood", 12, 18, 1, 6.0f, 0.2f, false, true});
    assert(debugger.endPass(1.25));
    debugger.setGpuTiming(3.2);
    debugger.setUploadBudget(0.7, 1024 * 512);
    debugger.setCullingCounters({100, 40, 5, 3});
    const auto frame = debugger.finishFrame(18.5);
    assert(frame.frameId == 42 && frame.drawCalls.size() == 2 && frame.triangles == 18);
    const auto hints = debugger.performanceHints(1, 16.67);
    assert(!hints.empty());
    assert(debugger.lastSnapshot().frameId == 42);
    assert(debugger.updateGpuTimingForFrame(42, 3.2));
    FrameSnapshot asynchronouslyUpdated;
    assert(debugger.snapshotForFrame(42, asynchronouslyUpdated));
    assert(asynchronouslyUpdated.gpuMs == 3.2);

    // Exercise asynchronous OpenGL timestamp query flow through a fake GL dispatch.
    OpenGlTimestampQueries gpuQueries;
    std::string timerError;
    assert(gpuQueries.initialize([](const char* name) -> void* {
        if (std::strcmp(name, "glGenQueries") == 0) return procAddress(&fakeGenQueries);
        if (std::strcmp(name, "glDeleteQueries") == 0) return procAddress(&fakeDeleteQueries);
        if (std::strcmp(name, "glQueryCounter") == 0) return procAddress(&fakeQueryCounter);
        if (std::strcmp(name, "glGetQueryObjectiv") == 0) return procAddress(&fakeGetQueryObjectiv);
        if (std::strcmp(name, "glGetQueryObjectui64v") == 0) return procAddress(&fakeGetQueryObjectui64v);
        return nullptr;
    }, &timerError));
    const auto token = gpuQueries.beginScope(77, 2, "opaque");
    assert(token != 0 && gpuQueries.endScope(token));
    assert(gpuQueries.poll().empty()); // No GL_QUERY_RESULT read until available.
    g_fakeGpuReady = true;
    const auto gpuResults = gpuQueries.poll();
    assert(gpuResults.size() == 1 && gpuResults[0].frameId == 77 && gpuResults[0].passIndex == 2);
    assert(gpuResults[0].milliseconds > 0.99 && gpuResults[0].milliseconds < 1.01);
    assert(g_fakeDeleteCalls == 1);
    gpuQueries.shutdown();

    CrashMetadata metadata;
    metadata.application = "IrrCry Editor Test";
    metadata.version = "rev8-test";
    metadata.configuration = "Debug";
    CrashReporter reporter(metadata);
    reporter.addBreadcrumb("Opened test scene");
    reporter.addBreadcrumb("Loaded prefab asset");
    assert(reporter.installPlatformCrashHandlers(std::filesystem::temp_directory_path() / "irrcry_rev8_platform_crash.txt"));
    reporter.uninstallPlatformCrashHandlers();
    reporter.uninstallTerminateHandler();
    const auto path = std::filesystem::temp_directory_path() / "irrcry_rev8_crash_report.txt";
    std::string error;
    assert(reporter.writeReport(path, "synthetic test crash", "test-stack", &error));
    std::ifstream input(path);
    const std::string report((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    assert(report.find("synthetic test crash") != std::string::npos);
    assert(report.find("Loaded prefab asset") != std::string::npos);
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    std::cout << "Frame capture, performance hints and crash context report passed\n";
    return 0;
}
