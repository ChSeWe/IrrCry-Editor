#pragma once
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <type_traits>

namespace irrcry::jobs {

/** Fixed-capacity linear arena. Not internally synchronized; use one arena per thread. */
class FrameArena final {
public:
    explicit FrameArena(std::size_t capacityBytes = 2u * 1024u * 1024u);
    ~FrameArena();
    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;
    FrameArena(FrameArena&& other) noexcept;
    FrameArena& operator=(FrameArena&& other) noexcept;

    void* allocate(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t));
    template<class T, class... Args> T* make(Args&&... args) {
        static_assert(std::is_trivially_destructible_v<T>,
                      "FrameArena::make requires trivially destructible types; destructors are not run on reset");
        return ::new (allocate(sizeof(T), alignof(T))) T(static_cast<Args&&>(args)...);
    }
    void reset() noexcept { offset_ = 0; }
    [[nodiscard]] std::size_t used() const noexcept { return offset_; }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return capacity_ - offset_; }
private:
    std::byte* data_{};
    std::size_t capacity_{};
    std::size_t offset_{};
};

/** Two frame arenas: beginFrame rotates and resets the arena that is no longer in flight. */
class DoubleBufferedFrameArena final {
public:
    explicit DoubleBufferedFrameArena(std::size_t bytesPerFrame = 2u * 1024u * 1024u)
        : arenas_{FrameArena(bytesPerFrame), FrameArena(bytesPerFrame)} {}
    FrameArena& beginFrame() noexcept { current_ ^= 1u; arenas_[current_].reset(); return arenas_[current_]; }
    [[nodiscard]] FrameArena& current() noexcept { return arenas_[current_]; }
    [[nodiscard]] const FrameArena& current() const noexcept { return arenas_[current_]; }
private:
    FrameArena arenas_[2];
    std::uint8_t current_{0};
};

} // namespace irrcry::jobs
