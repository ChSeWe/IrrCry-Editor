#pragma once

#include "graphics/upscaling/TemporalUpscaler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace irrcry::graphics::upscaling {

// Minimal GL function table to keep OpenGL headers out of the core library.
// The editor/runtime fills this table from its current GL context (glad, GLEW,
// Irrlicht extension loader, or platform getProcAddress).
struct OpenGlBufferApi {
    using GenBuffers = void (*)(int, std::uint32_t*);
    using BindBuffer = void (*)(std::uint32_t, std::uint32_t);
    using BufferData = void (*)(std::uint32_t, std::ptrdiff_t, const void*, std::uint32_t);
    using DeleteBuffers = void (*)(int, const std::uint32_t*);
    GenBuffers genBuffers{};
    BindBuffer bindBuffer{};
    BufferData bufferData{};
    DeleteBuffers deleteBuffers{};
};

class IGlSyclBufferInteropAdapter : public IGlSyclInteropAdapter {
public:
    virtual bool registerGlBuffer(unsigned slot, std::uint32_t buffer,
                                  std::size_t bytes, std::string* error) = 0;
    virtual void unregisterGlBuffer(unsigned slot) noexcept = 0;
    /** May block during shutdown only; must drain all queued device work before unregister. */
    virtual void waitForIdle() noexcept {}
};

enum class PboTarget : std::uint8_t { PixelPack, PixelUnpack };

struct PboSlotInfo {
    std::uint32_t buffer{};
    std::uint64_t event{};
    bool active{};
    bool pending{};
};

// Owns a small ring of GL pixel-pack or pixel-unpack buffers (separate rings
// can be used for framebuffer readback and texture upload) and delegates only
// the native sharing mechanism to the selected AdaptiveCpp backend. No map/wait call is
// made in this class; the render thread can skip a busy slot and keep displaying
// the previous resolved frame.
class GlPboInteropRing {
public:
    GlPboInteropRing(OpenGlBufferApi api, IGlSyclBufferInteropAdapter& adapter,
                    unsigned slots = 3, PboTarget target = PboTarget::PixelPack);
    ~GlPboInteropRing();
    GlPboInteropRing(const GlPboInteropRing&) = delete;
    GlPboInteropRing& operator=(const GlPboInteropRing&) = delete;

    bool initialize(std::size_t bytesPerSlot, std::string* error = nullptr);
    bool acquireForCompute(std::uint64_t glFence, unsigned& slotOut);
    bool releaseCompute(unsigned slot);
    [[nodiscard]] bool ready(unsigned slot) const;
    [[nodiscard]] std::uint32_t buffer(unsigned slot) const noexcept;
    [[nodiscard]] std::size_t bytesPerSlot() const noexcept { return m_bytesPerSlot; }
    [[nodiscard]] unsigned slotCount() const noexcept { return static_cast<unsigned>(m_slots.size()); }
    void shutdown() noexcept;

private:
    OpenGlBufferApi m_api;
    IGlSyclBufferInteropAdapter& m_adapter;
    std::vector<PboSlotInfo> m_slots;
    std::size_t m_bytesPerSlot{};
    unsigned m_nextSlot{};
    PboTarget m_target{PboTarget::PixelPack};
    bool m_initialized{};
};

} // namespace irrcry::graphics::upscaling
