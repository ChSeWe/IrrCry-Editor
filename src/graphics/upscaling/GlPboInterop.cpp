#include "graphics/upscaling/GlPboInterop.h"

#include <algorithm>
#include <limits>
#include <string>

namespace irrcry::graphics::upscaling {
namespace {
constexpr std::uint32_t GL_PIXEL_PACK_BUFFER = 0x88EB;
constexpr std::uint32_t GL_PIXEL_UNPACK_BUFFER = 0x88EC;
constexpr std::uint32_t GL_STREAM_COPY = 0x88E2;

std::uint32_t targetValue(PboTarget target) noexcept {
    return target == PboTarget::PixelPack ? GL_PIXEL_PACK_BUFFER : GL_PIXEL_UNPACK_BUFFER;
}
}

GlPboInteropRing::GlPboInteropRing(OpenGlBufferApi api,
                                   IGlSyclBufferInteropAdapter& adapter,
                                   unsigned slots, PboTarget target)
    : m_api(api), m_adapter(adapter), m_slots(std::clamp(slots, 2u, 8u)), m_target(target) {}

GlPboInteropRing::~GlPboInteropRing() { shutdown(); }

bool GlPboInteropRing::initialize(std::size_t bytesPerSlot, std::string* error) {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (m_initialized) return fail("PBO interop ring is already initialized");
    if (!m_api.genBuffers || !m_api.bindBuffer || !m_api.bufferData || !m_api.deleteBuffers)
        return fail("OpenGL buffer function table is incomplete");
    if (bytesPerSlot == 0 || bytesPerSlot > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()))
        return fail("PBO slot size is invalid or exceeds GLsizeiptr");

    const std::uint32_t glTarget = targetValue(m_target);
    std::vector<std::uint32_t> ids(m_slots.size(), 0);
    m_api.genBuffers(static_cast<int>(ids.size()), ids.data());
    if (std::any_of(ids.begin(), ids.end(), [](std::uint32_t id) { return id == 0; })) {
        for (auto& slot : m_slots) slot = {};
        m_api.deleteBuffers(static_cast<int>(ids.size()), ids.data());
        return fail("glGenBuffers returned a zero PBO handle");
    }

    std::size_t registered = 0;
    for (unsigned i = 0; i < ids.size(); ++i) {
        m_api.bindBuffer(glTarget, ids[i]);
        m_api.bufferData(glTarget, static_cast<std::ptrdiff_t>(bytesPerSlot), nullptr, GL_STREAM_COPY);
        std::string reason;
        if (!m_adapter.registerGlBuffer(i, ids[i], bytesPerSlot, &reason)) {
            for (std::size_t r = 0; r < registered; ++r) m_adapter.unregisterGlBuffer(static_cast<unsigned>(r));
            for (auto& slot : m_slots) slot = {};
            m_api.bindBuffer(glTarget, 0);
            m_api.deleteBuffers(static_cast<int>(ids.size()), ids.data());
            if (error) *error = reason.empty() ? "SYCL backend failed to register a GL buffer" : reason;
            return false;
        }
        ++registered;
        m_slots[i].buffer = ids[i];
    }
    m_api.bindBuffer(glTarget, 0);
    m_bytesPerSlot = bytesPerSlot;
    m_nextSlot = 0;
    m_initialized = true;
    return true;
}

bool GlPboInteropRing::acquireForCompute(std::uint64_t glFence, unsigned& slotOut) {
    if (!m_initialized) return false;
    for (unsigned attempt = 0; attempt < m_slots.size(); ++attempt) {
        const unsigned index = (m_nextSlot + attempt) % static_cast<unsigned>(m_slots.size());
        auto& slot = m_slots[index];
        if (slot.active) continue;
        if (slot.pending) {
            if (slot.event == 0 || !m_adapter.ready(slot.event)) continue;
            slot.pending = false;
            slot.event = 0;
        }
        std::uint64_t event = 0;
        if (!m_adapter.acquire(index, glFence, event)) continue;
        slot.event = event;
        slot.active = true;
        slotOut = index;
        m_nextSlot = (index + 1) % static_cast<unsigned>(m_slots.size());
        return true;
    }
    return false;
}

bool GlPboInteropRing::releaseCompute(unsigned index) {
    if (!m_initialized || index >= m_slots.size()) return false;
    auto& slot = m_slots[index];
    if (!slot.active) return false;
    const bool ok = m_adapter.release(index, slot.event);
    slot.active = false;
    slot.pending = ok && slot.event != 0;
    if (!ok) {
        m_adapter.cancel(index);
        slot.event = 0;
    }
    return ok;
}

bool GlPboInteropRing::ready(unsigned index) const {
    if (!m_initialized || index >= m_slots.size()) return false;
    const auto& slot = m_slots[index];
    return slot.pending && slot.event != 0 && m_adapter.ready(slot.event);
}

std::uint32_t GlPboInteropRing::buffer(unsigned index) const noexcept {
    return index < m_slots.size() ? m_slots[index].buffer : 0;
}

void GlPboInteropRing::shutdown() noexcept {
    if (!m_initialized) return;
    std::vector<std::uint32_t> ids;
    ids.reserve(m_slots.size());
    for (unsigned i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].active) m_adapter.cancel(i);
    }
    m_adapter.waitForIdle();
    for (unsigned i = 0; i < m_slots.size(); ++i) {
        m_adapter.unregisterGlBuffer(i);
        if (m_slots[i].buffer != 0) ids.push_back(m_slots[i].buffer);
        m_slots[i] = {};
    }
    if (m_api.bindBuffer) m_api.bindBuffer(targetValue(m_target), 0);
    if (m_api.deleteBuffers && !ids.empty())
        m_api.deleteBuffers(static_cast<int>(ids.size()), ids.data());
    m_bytesPerSlot = 0;
    m_nextSlot = 0;
    m_initialized = false;
}

} // namespace irrcry::graphics::upscaling
