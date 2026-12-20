#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace irrcry::graphics::upscaling {

struct CudaSm30DeviceInfo {
    int ordinal{-1};
    int computeMajor{};
    int computeMinor{};
    std::string name;
};

enum class GlFencePoll : std::uint8_t { Ready, Pending, Failed };

// Optional adapter for the separately built OpenDLSS-NR CUDA SM30 library.
// The CUDA DLL/SO is loaded at runtime, so the editor itself has no CUDA SDK
// or CUDA runtime link dependency. This backend currently exposes the port's
// block-0 validation/operator API, not a complete 71-block image renderer.
class CudaSm30NrBackend {
public:
    using GlClientWaitSync = unsigned int (*)(void* sync, unsigned int flags,
                                               std::uint64_t timeoutNanoseconds);

    CudaSm30NrBackend();
    ~CudaSm30NrBackend();
    CudaSm30NrBackend(const CudaSm30NrBackend&) = delete;
    CudaSm30NrBackend& operator=(const CudaSm30NrBackend&) = delete;
    CudaSm30NrBackend(CudaSm30NrBackend&&) noexcept;
    CudaSm30NrBackend& operator=(CudaSm30NrBackend&&) noexcept;

    // Searches for nr_cuda_sm30.dll / libnr_cuda_sm30.so and selects the first
    // CUDA CC 3.x device accepted by the port. No device is a normal fallback.
    bool initialize(std::string* error = nullptr, bool requireCurrentGlContext = false);
    void shutdown() noexcept;
    [[nodiscard]] bool initialized() const noexcept;
    [[nodiscard]] const CudaSm30DeviceInfo& deviceInfo() const noexcept;
    [[nodiscard]] std::string lastError() const;

    bool loadModel(const std::string& modelDirectory, bool verifyHashes = true,
                   std::string* error = nullptr);
    void unloadModel() noexcept;

    // Runs only the port's implemented block-0 composite. Input is host f32
    // [width*height][16], output is E4M3 [width*height][32]. Dimensions must
    // be multiples of 8. This is not a full neural-rendering frame output.
    bool runBlock0(const std::vector<float>& features, int width, int height,
                   std::vector<std::uint8_t>& outputE4M3,
                   std::string* error = nullptr);

    // Native CUDA/OpenGL PBO sharing. A current GL context must be active when
    // registering/unregistering. Poll GLsync non-blockingly before map; poll
    // the CUDA event returned by unmap before GL consumes the PBO again.
    bool registerGlBuffer(std::uint32_t glBuffer, std::uintptr_t& resource,
                          std::string* error = nullptr);
    bool unregisterGlBuffer(std::uintptr_t resource, std::string* error = nullptr);
    bool mapGlBuffer(std::uintptr_t resource, void*& devicePointer,
                     std::size_t& bytes, std::string* error = nullptr);
    bool unmapGlBuffer(std::uintptr_t resource, std::uintptr_t& completionEvent,
                       std::string* error = nullptr);
    GlFencePoll pollGlFence(void* glSync, GlClientWaitSync waitSync,
                            bool flushCommands = true) const noexcept;
    GlFencePoll pollCudaEvent(std::uintptr_t completionEvent) const noexcept;
    void releaseCudaEvent(std::uintptr_t completionEvent) noexcept;
    bool synchronize(std::string* error = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace irrcry::graphics::upscaling
