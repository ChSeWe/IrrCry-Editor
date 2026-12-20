#include "graphics/upscaling/CudaSm30NrBackend.h"

#include <algorithm>
#include <limits>
#include <utility>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX /* windows.h's min/max macros break std::min and numeric_limits::max below */
#  include <windows.h>
#else
#  include <dlfcn.h>
#endif

#include "nr_cuda_sm30.h"

namespace irrcry::graphics::upscaling {
namespace {
constexpr unsigned int GlAlreadySignaled = 0x911A;
constexpr unsigned int GlTimeoutExpired = 0x911B;
constexpr unsigned int GlConditionSatisfied = 0x911C;
constexpr unsigned int GlWaitFailed = 0x911D;
constexpr unsigned int GlSyncFlushCommandsBit = 0x00000001u;

#if defined(_WIN32)
using Module = HMODULE;
Module openModule(const char* name) { return LoadLibraryA(name); }
void closeModule(Module module) { if (module) FreeLibrary(module); }
void* findSymbol(Module module, const char* name) {
    return reinterpret_cast<void*>(GetProcAddress(module, name));
}
#else
using Module = void*;
Module openModule(const char* name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); }
void closeModule(Module module) { if (module) dlclose(module); }
void* findSymbol(Module module, const char* name) { return dlsym(module, name); }
#endif

template <typename T>
bool bindSymbol(Module module, const char* name, T& out) {
    out = reinterpret_cast<T>(findSymbol(module, name));
    return out != nullptr;
}
}

struct CudaSm30NrBackend::Impl {
    Module module{};
    void* context{};
    void* model{};
    CudaSm30DeviceInfo device;
    std::string error;

    using AbiVersion = std::uint32_t (*)();
    using DeviceCount = int (*)(int*);
    using GlDeviceCount = int (*)(int*, int*, int);
    using DeviceInfo = int (*)(int, int*, int*, char*, std::size_t);
    using ContextCreate = int (*)(void**, int);
    using ContextDestroy = int (*)(void*);
    using CheckContext = int (*)(void*);
    using LastError = const char* (*)(void*);
    using ModelLoad = int (*)(void*, void**, const char*, int);
    using ModelUnload = int (*)(void*, void*);
    using MemAlloc = int (*)(void*, void**, std::size_t);
    using MemFree = int (*)(void*, void*);
    using MemUpload = int (*)(void*, void*, const void*, std::size_t);
    using MemDownload = int (*)(void*, void*, const void*, std::size_t);
    using Block0 = int (*)(void*, std::uint8_t*, const void*, const void*, int,
                           int, int, nr_sm30_block0_captures*);
    using GlRegister = int (*)(void*, std::uint32_t, unsigned int, void**);
    using GlUnregister = int (*)(void*, void*);
    using GlMap = int (*)(void*, void*, void**, std::size_t*);
    using GlUnmap = int (*)(void*, void*, void**);
    using GlEventQuery = int (*)(void*, void*);
    using GlEventDestroy = int (*)(void*, void*);
    using Sync = int (*)(void*);

    AbiVersion abiVersion{};
    DeviceCount deviceCount{};
    GlDeviceCount glDeviceCount{};
    DeviceInfo deviceInfoFn{};
    ContextCreate contextCreate{};
    ContextDestroy contextDestroy{};
    CheckContext checkContext{};
    LastError lastErrorFn{};
    ModelLoad modelLoad{};
    ModelUnload modelUnload{};
    MemAlloc memAlloc{};
    MemFree memFree{};
    MemUpload memUpload{};
    MemDownload memDownload{};
    Block0 block0{};
    GlRegister glRegister{};
    GlUnregister glUnregister{};
    GlMap glMap{};
    GlUnmap glUnmap{};
    GlEventQuery glEventQuery{};
    GlEventDestroy glEventDestroy{};
    Sync sync{};

    bool loadApi() {
#if defined(_WIN32)
        const char* names[] = {"nr_cuda_sm30.dll", "libnr_cuda_sm30.dll"};
#else
        const char* names[] = {"./libnr_cuda_sm30.so", "./nr_cuda_sm30.so", "libnr_cuda_sm30.so", "nr_cuda_sm30.so"};
#endif
        for (const char* name : names) {
            module = openModule(name);
            if (module) break;
        }
        if (!module) { error = "CUDA SM30 backend library was not found"; return false; }
#define NR_BIND(field, symbol) if (!bindSymbol(module, symbol, field)) { error = "CUDA backend is missing symbol: " symbol; return false; }
        NR_BIND(abiVersion, "nr_sm30_abi_version");
        NR_BIND(deviceCount, "nr_sm30_device_count");
        NR_BIND(glDeviceCount, "nr_sm30_gl_device_count");
        NR_BIND(deviceInfoFn, "nr_sm30_device_info");
        NR_BIND(contextCreate, "nr_sm30_context_create");
        NR_BIND(contextDestroy, "nr_sm30_context_destroy");
        NR_BIND(checkContext, "nr_sm30_check_context");
        NR_BIND(lastErrorFn, "nr_sm30_last_error");
        NR_BIND(modelLoad, "nr_sm30_model_load");
        NR_BIND(modelUnload, "nr_sm30_model_unload");
        NR_BIND(memAlloc, "nr_sm30_mem_alloc");
        NR_BIND(memFree, "nr_sm30_mem_free");
        NR_BIND(memUpload, "nr_sm30_mem_upload");
        NR_BIND(memDownload, "nr_sm30_mem_download");
        NR_BIND(block0, "nr_sm30_block0");
        NR_BIND(glRegister, "nr_sm30_gl_register_buffer");
        NR_BIND(glUnregister, "nr_sm30_gl_unregister_buffer");
        NR_BIND(glMap, "nr_sm30_gl_map_buffer");
        NR_BIND(glUnmap, "nr_sm30_gl_unmap_buffer");
        NR_BIND(glEventQuery, "nr_sm30_gl_event_query");
        NR_BIND(glEventDestroy, "nr_sm30_gl_event_destroy");
        NR_BIND(sync, "nr_sm30_sync");
#undef NR_BIND
        if (abiVersion() != NR_SM30_ABI_VERSION) {
            error = "CUDA SM30 backend ABI version mismatch";
            return false;
        }
        return true;
    }

    std::string apiError(int status) const {
        if (lastErrorFn && context) {
            const char* text = lastErrorFn(context);
            if (text && *text) return text;
        }
        return "CUDA SM30 API returned status " + std::to_string(status);
    }
};

CudaSm30NrBackend::CudaSm30NrBackend() : m_impl(std::make_unique<Impl>()) {}
CudaSm30NrBackend::~CudaSm30NrBackend() { shutdown(); }
CudaSm30NrBackend::CudaSm30NrBackend(CudaSm30NrBackend&&) noexcept = default;
CudaSm30NrBackend& CudaSm30NrBackend::operator=(CudaSm30NrBackend&&) noexcept = default;

bool CudaSm30NrBackend::initialize(std::string* error, bool requireCurrentGlContext) {
    shutdown();
    auto& p = *m_impl;
    if (!p.loadApi()) { const std::string reason = p.error; shutdown(); p.error = reason; if (error) *error = reason; return false; }
    int count = 0;
    int status = p.deviceCount(&count);
    if (status != NR_SM30_OK || count <= 0) {
        p.error = status == NR_SM30_OK ? "No CUDA-capable device was found" : p.apiError(status);
        if (error) *error = p.error;
        shutdown();
        return false;
    }
    std::vector<int> candidateOrdinals;
    if (requireCurrentGlContext) {
        std::vector<int> glOrdinals(static_cast<std::size_t>(count));
        int glCount = 0;
        status = p.glDeviceCount(&glCount, glOrdinals.data(), count);
        if (status != NR_SM30_OK || glCount <= 0) {
            p.error = "No CUDA device is associated with the current OpenGL context";
            if (error) *error = p.error;
            shutdown(); p.error = "No CUDA device is associated with the current OpenGL context";
            return false;
        }
        glCount = std::min(glCount, count);
        candidateOrdinals.assign(glOrdinals.begin(), glOrdinals.begin() + glCount);
    } else {
        candidateOrdinals.resize(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) candidateOrdinals[static_cast<std::size_t>(i)] = i;
    }
    for (int ordinal : candidateOrdinals) {
        int major = 0, minor = 0;
        char name[256]{};
        status = p.deviceInfoFn(ordinal, &major, &minor, name, sizeof(name));
        if (status != NR_SM30_OK || major != 3) continue;
        p.device = {ordinal, major, minor, name};
        status = p.contextCreate(&p.context, ordinal);
        if (status == NR_SM30_OK && p.context && p.checkContext(p.context) == NR_SM30_OK) {
            p.error.clear();
            return true;
        }
        p.context = nullptr;
    }
    p.error = "No supported CUDA compute-capability 3.x device could create an SM30 context";
    if (error) *error = p.error;
    shutdown();
    return false;
}

void CudaSm30NrBackend::shutdown() noexcept {
    if (!m_impl) return;
    auto& p = *m_impl;
    if (p.context && p.model && p.modelUnload) p.modelUnload(p.context, p.model);
    p.model = nullptr;
    if (p.context && p.contextDestroy) p.contextDestroy(p.context);
    p.context = nullptr;
    if (p.module) closeModule(p.module);
    p.module = {};
    p.device = {};
    p.error.clear();
}

bool CudaSm30NrBackend::initialized() const noexcept { return m_impl && m_impl->context; }
const CudaSm30DeviceInfo& CudaSm30NrBackend::deviceInfo() const noexcept {
    static const CudaSm30DeviceInfo empty{};
    return m_impl ? m_impl->device : empty;
}
std::string CudaSm30NrBackend::lastError() const { return m_impl ? m_impl->error : "backend not initialized"; }

bool CudaSm30NrBackend::loadModel(const std::string& directory, bool verifyHashes,
                                  std::string* error) {
    if (!initialized() || directory.empty()) {
        if (error) *error = "CUDA backend is not initialized or model path is empty";
        return false;
    }
    auto& p = *m_impl;
    if (p.model) { p.modelUnload(p.context, p.model); p.model = nullptr; }
    const int status = p.modelLoad(p.context, &p.model, directory.c_str(), verifyHashes ? 1 : 0);
    if (status != NR_SM30_OK) {
        p.error = p.apiError(status);
        if (error) *error = p.error;
        p.model = nullptr;
        return false;
    }
    p.error.clear();
    return true;
}

void CudaSm30NrBackend::unloadModel() noexcept {
    if (m_impl && m_impl->context && m_impl->model) {
        m_impl->modelUnload(m_impl->context, m_impl->model);
        m_impl->model = nullptr;
    }
}

bool CudaSm30NrBackend::runBlock0(const std::vector<float>& features, int width, int height,
                                  std::vector<std::uint8_t>& output, std::string* error) {
    if (!initialized() || !m_impl->model || width <= 0 || height <= 0 ||
        (width % 8) != 0 || (height % 8) != 0) {
        if (error) *error = "Block-0 requires an initialized model and positive dimensions divisible by 8";
        return false;
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h) {
        if (error) *error = "Block-0 dimensions overflow size_t";
        return false;
    }
    const std::size_t rows = w * h;
    if (rows > std::numeric_limits<std::size_t>::max() / (16u * sizeof(float)) ||
        rows > std::numeric_limits<std::size_t>::max() / 32u ||
        features.size() != rows * 16u) {
        if (error) *error = "Block-0 feature tensor has an invalid element count";
        return false;
    }
    auto& p = *m_impl;
    void* deviceFeatures = nullptr;
    void* deviceOutput = nullptr;
    const std::size_t inputBytes = rows * 16u * sizeof(float);
    const std::size_t outputBytes = rows * 32u;
    int status = p.memAlloc(p.context, &deviceFeatures, inputBytes);
    if (status == NR_SM30_OK) status = p.memAlloc(p.context, &deviceOutput, outputBytes);
    if (status == NR_SM30_OK) status = p.memUpload(p.context, deviceFeatures, features.data(), inputBytes);
    if (status == NR_SM30_OK)
        status = p.block0(p.context, static_cast<std::uint8_t*>(deviceOutput), deviceFeatures,
                          p.model, NR_SM30_CONTRACT_CANONICAL, width, height, nullptr);
    output.resize(outputBytes);
    if (status == NR_SM30_OK) status = p.memDownload(p.context, output.data(), deviceOutput, outputBytes);
    if (deviceOutput) p.memFree(p.context, deviceOutput);
    if (deviceFeatures) p.memFree(p.context, deviceFeatures);
    if (status != NR_SM30_OK) {
        output.clear(); p.error = p.apiError(status); if (error) *error = p.error; return false;
    }
    p.error.clear();
    return true;
}

bool CudaSm30NrBackend::registerGlBuffer(std::uint32_t glBuffer, std::uintptr_t& resource,
                                         std::string* error) {
    resource = 0;
    if (!initialized() || glBuffer == 0) { if (error) *error = "Invalid CUDA context or GL buffer"; return false; }
    void* handle = nullptr;
    const int status = m_impl->glRegister(m_impl->context, glBuffer, 0u, &handle);
    if (status != NR_SM30_OK || !handle) {
        m_impl->error = m_impl->apiError(status);
        if (error) *error = m_impl->error;
        return false;
    }
    resource = reinterpret_cast<std::uintptr_t>(handle);
    return true;
}

bool CudaSm30NrBackend::unregisterGlBuffer(std::uintptr_t resource, std::string* error) {
    if (!initialized() || resource == 0) { if (error) *error = "Invalid CUDA GL resource"; return false; }
    const int status = m_impl->glUnregister(m_impl->context, reinterpret_cast<void*>(resource));
    if (status != NR_SM30_OK) { m_impl->error = m_impl->apiError(status); if (error) *error = m_impl->error; return false; }
    return true;
}

bool CudaSm30NrBackend::mapGlBuffer(std::uintptr_t resource, void*& pointer,
                                    std::size_t& bytes, std::string* error) {
    pointer = nullptr; bytes = 0;
    if (!initialized() || resource == 0) { if (error) *error = "Invalid CUDA GL resource"; return false; }
    const int status = m_impl->glMap(m_impl->context, reinterpret_cast<void*>(resource), &pointer, &bytes);
    if (status != NR_SM30_OK) { m_impl->error = m_impl->apiError(status); if (error) *error = m_impl->error; return false; }
    return true;
}

bool CudaSm30NrBackend::unmapGlBuffer(std::uintptr_t resource, std::uintptr_t& event,
                                      std::string* error) {
    event = 0;
    if (!initialized() || resource == 0) { if (error) *error = "Invalid CUDA GL resource"; return false; }
    void* handle = nullptr;
    const int status = m_impl->glUnmap(m_impl->context, reinterpret_cast<void*>(resource), &handle);
    if (status != NR_SM30_OK) { m_impl->error = m_impl->apiError(status); if (error) *error = m_impl->error; return false; }
    event = reinterpret_cast<std::uintptr_t>(handle); // zero means the unmap was synchronously completed
    return true;
}

GlFencePoll CudaSm30NrBackend::pollGlFence(void* fence, GlClientWaitSync waitSync,
                                           bool flushCommands) const noexcept {
    if (!fence) return GlFencePoll::Ready;
    if (!waitSync) return GlFencePoll::Failed;
    const unsigned int flags = flushCommands ? GlSyncFlushCommandsBit : 0u;
    const unsigned int result = waitSync(fence, flags, 0u);
    if (result == GlAlreadySignaled || result == GlConditionSatisfied) return GlFencePoll::Ready;
    if (result == GlTimeoutExpired) return GlFencePoll::Pending;
    return GlFencePoll::Failed;
}

GlFencePoll CudaSm30NrBackend::pollCudaEvent(std::uintptr_t event) const noexcept {
    if (!initialized() || event == 0) return GlFencePoll::Failed;
    const int status = m_impl->glEventQuery(m_impl->context, reinterpret_cast<void*>(event));
    if (status == NR_SM30_OK) return GlFencePoll::Ready;
    if (status == NR_SM30_STATUS_PENDING) return GlFencePoll::Pending;
    return GlFencePoll::Failed;
}

void CudaSm30NrBackend::releaseCudaEvent(std::uintptr_t event) noexcept {
    if (initialized() && event != 0)
        m_impl->glEventDestroy(m_impl->context, reinterpret_cast<void*>(event));
}

bool CudaSm30NrBackend::synchronize(std::string* error) {
    if (!initialized()) { if (error) *error = "CUDA backend is not initialized"; return false; }
    const int status = m_impl->sync(m_impl->context);
    if (status != NR_SM30_OK) { m_impl->error = m_impl->apiError(status); if (error) *error = m_impl->error; return false; }
    return true;
}

} // namespace irrcry::graphics::upscaling
