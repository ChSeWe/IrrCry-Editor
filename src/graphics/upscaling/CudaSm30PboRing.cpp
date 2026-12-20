#include "graphics/upscaling/CudaSm30PboRing.h"

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

namespace irrcry::graphics::upscaling {
namespace {
constexpr std::uint32_t GlPixelPackBuffer = 0x88EBu;
constexpr std::uint32_t GlPixelUnpackBuffer = 0x88ECu;
constexpr std::uint32_t GlStreamCopy = 0x88E2u;
std::uint32_t glTarget(PboTarget target) noexcept {
    return target == PboTarget::PixelPack ? GlPixelPackBuffer : GlPixelUnpackBuffer;
}
}

CudaSm30PboRing::CudaSm30PboRing(OpenGlBufferApi gl, CudaSm30NrBackend& cuda,
                                 unsigned slots, PboTarget target)
    : m_gl(gl), m_cuda(cuda), m_slots(std::clamp(slots, 2u, 8u)), m_target(target) {}

CudaSm30PboRing::~CudaSm30PboRing() { shutdown(); }

bool CudaSm30PboRing::initialize(std::size_t bytesPerSlot, std::string* error) {
    const auto fail = [&](const char* reason) { if (error) *error = reason; return false; };
    if (m_initialized) return fail("CUDA PBO ring is already initialized");
    if (!m_cuda.initialized()) return fail("CUDA SM30 backend is not initialized");
    if (!m_gl.genBuffers || !m_gl.bindBuffer || !m_gl.bufferData || !m_gl.deleteBuffers)
        return fail("OpenGL buffer function table is incomplete");
    if (!bytesPerSlot || bytesPerSlot > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()))
        return fail("PBO size is invalid or exceeds GLsizeiptr");

    const auto target = glTarget(m_target);
    std::vector<std::uint32_t> ids(m_slots.size(), 0);
    m_gl.genBuffers(static_cast<int>(ids.size()), ids.data());
    if (std::any_of(ids.begin(), ids.end(), [](std::uint32_t id) { return id == 0; })) {
        m_gl.deleteBuffers(static_cast<int>(ids.size()), ids.data());
        return fail("glGenBuffers returned a zero PBO handle");
    }

    for (std::size_t i = 0; i < ids.size(); ++i) {
        m_gl.bindBuffer(target, ids[i]);
        m_gl.bufferData(target, static_cast<std::ptrdiff_t>(bytesPerSlot), nullptr, GlStreamCopy);
        std::string why;
        std::uintptr_t resource = 0;
        if (!m_cuda.registerGlBuffer(ids[i], resource, &why)) {
            for (std::size_t j = 0; j < i; ++j) m_cuda.unregisterGlBuffer(m_slots[j].resource);
            m_gl.bindBuffer(target, 0);
            m_gl.deleteBuffers(static_cast<int>(ids.size()), ids.data());
            if (error) *error = why.empty() ? "CUDA failed to register an OpenGL PBO" : why;
            return false;
        }
        m_slots[i].buffer = ids[i];
        m_slots[i].resource = resource;
    }
    m_gl.bindBuffer(target, 0);
    m_bytesPerSlot = bytesPerSlot;
    m_initialized = true;
    return true;
}

bool CudaSm30PboRing::acquireForCuda(unsigned index, void* glFence,
                                     CudaSm30NrBackend::GlClientWaitSync waitSync,
                                     void*& devicePointer, std::size_t& bytes) {
    devicePointer = nullptr;
    bytes = 0;
    if (!m_initialized || index >= m_slots.size()) return false;
    auto& slot = m_slots[index];
    if (slot.mapped) return false;
    if (slot.pending) {
        const auto state = m_cuda.pollCudaEvent(slot.completionEvent);
        if (state != GlFencePoll::Ready) return false;
        m_cuda.releaseCudaEvent(slot.completionEvent);
        slot.completionEvent = 0;
        slot.pending = false;
    }
    if (m_cuda.pollGlFence(glFence, waitSync) != GlFencePoll::Ready) return false;
    if (!m_cuda.mapGlBuffer(slot.resource, devicePointer, bytes)) return false;
    slot.mapped = true;
    return true;
}

bool CudaSm30PboRing::releaseFromCuda(unsigned index) {
    if (!m_initialized || index >= m_slots.size()) return false;
    auto& slot = m_slots[index];
    if (!slot.mapped || slot.pending) return false;
    if (!m_cuda.unmapGlBuffer(slot.resource, slot.completionEvent)) return false;
    slot.mapped = false;
    slot.pending = slot.completionEvent != 0;
    return true;
}

bool CudaSm30PboRing::readyForGl(unsigned index) {
    if (!m_initialized || index >= m_slots.size()) return false;
    auto& slot = m_slots[index];
    if (slot.mapped) return false;
    if (!slot.pending) return true;
    if (m_cuda.pollCudaEvent(slot.completionEvent) != GlFencePoll::Ready) return false;
    m_cuda.releaseCudaEvent(slot.completionEvent);
    slot.completionEvent = 0;
    slot.pending = false;
    return true;
}

std::uint32_t CudaSm30PboRing::buffer(unsigned index) const noexcept {
    return index < m_slots.size() ? m_slots[index].buffer : 0;
}
unsigned CudaSm30PboRing::slotCount() const noexcept { return static_cast<unsigned>(m_slots.size()); }

void CudaSm30PboRing::shutdown() noexcept {
    if (!m_initialized) return;
    const auto target = glTarget(m_target);
    std::vector<std::uint32_t> ids;
    ids.reserve(m_slots.size());
    for (auto& slot : m_slots) {
        if (slot.mapped) {
            std::uintptr_t event = 0;
            if (m_cuda.unmapGlBuffer(slot.resource, event)) slot.completionEvent = event;
            slot.mapped = false;
            slot.pending = slot.completionEvent != 0;
        }
    }
    // Teardown is the only blocking path: wait for all queued unmaps before
    // unregistering CUDA graphics resources or deleting the GL buffers.
    m_cuda.synchronize();
    for (auto& slot : m_slots) {
        if (slot.completionEvent) m_cuda.releaseCudaEvent(slot.completionEvent);
        if (slot.resource) m_cuda.unregisterGlBuffer(slot.resource);
        if (slot.buffer) ids.push_back(slot.buffer);
        slot = {};
    }
    if (m_gl.bindBuffer) m_gl.bindBuffer(target, 0);
    if (m_gl.deleteBuffers && !ids.empty()) m_gl.deleteBuffers(static_cast<int>(ids.size()), ids.data());
    m_bytesPerSlot = 0;
    m_initialized = false;
}

} // namespace irrcry::graphics::upscaling
