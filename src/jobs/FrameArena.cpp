#include "jobs/FrameArena.h"
#include <algorithm>
#include <utility>

namespace irrcry::jobs {
FrameArena::FrameArena(std::size_t capacityBytes) : capacity_(std::max<std::size_t>(capacityBytes, 64)) {
    data_ = static_cast<std::byte*>(::operator new(capacity_, std::align_val_t(64)));
}
FrameArena::~FrameArena() { if (data_) ::operator delete(data_, std::align_val_t(64)); }
FrameArena::FrameArena(FrameArena&& other) noexcept : data_(std::exchange(other.data_, nullptr)), capacity_(std::exchange(other.capacity_, 0)), offset_(std::exchange(other.offset_, 0)) {}
FrameArena& FrameArena::operator=(FrameArena&& other) noexcept {
    if (this == &other) return *this;
    if (data_) ::operator delete(data_, std::align_val_t(64));
    data_ = std::exchange(other.data_, nullptr); capacity_ = std::exchange(other.capacity_, 0); offset_ = std::exchange(other.offset_, 0); return *this;
}
void* FrameArena::allocate(std::size_t bytes, std::size_t alignment) {
    if (!data_) throw std::bad_alloc();
    if (alignment == 0 || (alignment & (alignment - 1)) != 0 || alignment > 64)
        throw std::invalid_argument("FrameArena alignment must be a power of two <= 64");
    const auto aligned = (offset_ + alignment - 1) & ~(alignment - 1);
    if (bytes > capacity_ || aligned > capacity_ - bytes) throw std::bad_alloc();
    auto* result = data_ + aligned; offset_ = aligned + bytes; return result;
}
} // namespace irrcry::jobs
