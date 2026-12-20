#pragma once

#include "graphics/upscaling/CudaSm30NrBackend.h"
#include "graphics/upscaling/GlPboInterop.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace irrcry::graphics::upscaling {

// Triple-buffered CUDA/OpenGL PBO ring. GL fences are polled with timeout=0;
// CUDA completion is polled through cudaEventQuery. The render thread never
// blocks while acquiring a frame slot. A mapped slot is exclusively owned by
// CUDA until releaseFromCuda() queues unmap on the CUDA stream.
class CudaSm30PboRing {
public:
    CudaSm30PboRing(OpenGlBufferApi gl, CudaSm30NrBackend& cuda,
                    unsigned slots = 3, PboTarget target = PboTarget::PixelPack);
    ~CudaSm30PboRing();
    CudaSm30PboRing(const CudaSm30PboRing&) = delete;
    CudaSm30PboRing& operator=(const CudaSm30PboRing&) = delete;

    bool initialize(std::size_t bytesPerSlot, std::string* error = nullptr);
    bool acquireForCuda(unsigned slot, void* glFence,
                        CudaSm30NrBackend::GlClientWaitSync waitSync,
                        void*& devicePointer, std::size_t& bytes);
    bool releaseFromCuda(unsigned slot);
    bool readyForGl(unsigned slot);
    [[nodiscard]] std::uint32_t buffer(unsigned slot) const noexcept;
    [[nodiscard]] unsigned slotCount() const noexcept;
    void shutdown() noexcept;

private:
    struct Slot {
        std::uint32_t buffer{};
        std::uintptr_t resource{};
        std::uintptr_t completionEvent{};
        bool mapped{};
        bool pending{};
    };
    OpenGlBufferApi m_gl;
    CudaSm30NrBackend& m_cuda;
    std::vector<Slot> m_slots;
    std::size_t m_bytesPerSlot{};
    PboTarget m_target{PboTarget::PixelPack};
    bool m_initialized{};
};

} // namespace irrcry::graphics::upscaling
