#include "graphics/upscaling/AdaptiveCppKernelRuntime.h"
#include <utility>
#ifdef _WIN32
#  define NOMINMAX
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

namespace irrcry::graphics::upscaling {
namespace {
void* openLibrary(const std::filesystem::path& path) noexcept {
#ifdef _WIN32
    return reinterpret_cast<void*>(LoadLibraryW(path.c_str()));
#else
    return ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}
void closeLibrary(void* library) noexcept {
    if (!library) return;
#ifdef _WIN32
    (void)FreeLibrary(reinterpret_cast<HMODULE>(library));
#else
    (void)::dlclose(library);
#endif
}
void* findSymbol(void* library, const char* name) noexcept {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(library), name));
#else
    return ::dlsym(library, name);
#endif
}
}

AdaptiveCppKernelRuntime::~AdaptiveCppKernelRuntime() { unload(); }

bool AdaptiveCppKernelRuntime::load(const std::filesystem::path& path,
                                    AdaptiveCppRuntimeConfig config, std::string* error) {
    if (loaded()) { if (error) *error = "AdaptiveCpp kernel library is already loaded"; return false; }
    if (!configureAdaptiveCppRuntime(config, error)) return false;
    void* library = openLibrary(path);
    if (!library) {
#ifdef _WIN32
        if (error) *error = "LoadLibraryW failed for AdaptiveCpp kernel library";
#else
        const char* reason = ::dlerror();
        if (error) *error = reason ? reason : "dlopen failed for AdaptiveCpp kernel library";
#endif
        return false;
    }
    const auto upscale = reinterpret_cast<UpscaleFn>(findSymbol(library, "irrcry_sycl_temporal_upscale"));
    const auto complete = reinterpret_cast<CompleteFn>(findSymbol(library, "irrcry_sycl_event_complete"));
    const auto wait = reinterpret_cast<WaitFn>(findSymbol(library, "irrcry_sycl_event_wait"));
    const auto release = reinterpret_cast<ReleaseFn>(findSymbol(library, "irrcry_sycl_event_release"));
    if (!upscale || !complete || !wait || !release) {
        closeLibrary(library);
        if (error) *error = "AdaptiveCpp library is missing one or more required C ABI entry points";
        return false;
    }
    library_ = library; upscale_ = upscale; complete_ = complete; wait_ = wait; release_ = release;
    return true;
}

void AdaptiveCppKernelRuntime::unload() noexcept {
    if (!library_) return;
    // Blocking is restricted to teardown; the frame loop only polls eventReady().
    for (auto* event : events_) { wait_(event); release_(event); }
    events_.clear();
    closeLibrary(library_);
    library_ = nullptr; upscale_ = nullptr; complete_ = nullptr; wait_ = nullptr; release_ = nullptr;
}

IrrCrySyclEvent* AdaptiveCppKernelRuntime::dispatch(const AdaptiveCppFrameBuffers& b,
                                                     IrrCrySyclTemporalParams p) noexcept {
    if (!upscale_ || !b.currentRgba || !b.outputRgba) return nullptr;
    auto* event = upscale_(b.currentRgba, b.historyRgba, b.motionX, b.motionY,
        b.currentDepth, b.historyDepth, b.reactiveMask, b.historyConfidence,
        b.historyVariance, b.outputRgba, b.outputConfidence, b.outputVariance, &p);
    if (event) events_.insert(event);
    return event;
}

bool AdaptiveCppKernelRuntime::eventReady(IrrCrySyclEvent* event) const noexcept {
    return event && complete_ && complete_(event) != 0;
}

void AdaptiveCppKernelRuntime::releaseEvent(IrrCrySyclEvent* event) noexcept {
    if (!event || !release_) return;
    const auto it = events_.find(event);
    if (it == events_.end()) return;
    if (!eventReady(event)) return;
    release_(event); events_.erase(it);
}

} // namespace irrcry::graphics::upscaling
