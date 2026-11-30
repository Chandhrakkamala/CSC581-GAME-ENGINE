#pragma once
// Stack (marker) allocator for per-call scratch memory (Memory lecture,
// slides 5-6). One block is reserved up front; allocate() moves the top up,
// freeToMarker() moves it back down, so it never fragments. Only trivially
// destructible data belongs here: rolling back runs no destructors.
// Single-threaded, like the engine's pools.
#include "engine/memory/MemoryStats.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>

namespace arcade {

class StackAllocator {
public:
    using Marker = std::size_t;  // offset of the top of the stack

    explicit StackAllocator(std::size_t bytes) : capacity_(bytes) {
        if (bytes == 0) throw std::invalid_argument("stack allocator needs a non-zero size");
        base_.reset(static_cast<unsigned char*>(::operator new(bytes, std::align_val_t{kBaseAlignment})));
    }
    StackAllocator(const StackAllocator&) = delete;
    StackAllocator& operator=(const StackAllocator&) = delete;

    // `bytes` aligned to `alignment` (a power of two), or nullptr if it does
    // not fit. A failed call leaves the stack unchanged.
    void* allocate(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t)) {
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            throw std::invalid_argument("alignment must be a power of two");
        }
        const auto base = reinterpret_cast<std::uintptr_t>(base_.get());
        const std::size_t start = ((base + top_ + alignment - 1) & ~(alignment - 1)) - base;
        if (start > capacity_ || bytes > capacity_ - start) {
            ++failed_;
            return nullptr;
        }
        top_ = start + bytes;
        if (top_ > peak_) peak_ = top_;
        ++allocations_;
        return base_.get() + start;
    }

    // Uninitialized array of `count` T, or nullptr if it does not fit.
    template<class T> T* makeArray(std::size_t count) {
        static_assert(std::is_trivially_destructible_v<T>, "StackAllocator never runs destructors");
        if (count > static_cast<std::size_t>(-1) / sizeof(T)) return nullptr;
        return static_cast<T*>(allocate(sizeof(T) * count, alignof(T)));
    }

    Marker getMarker() const noexcept { return top_; }
    void freeToMarker(Marker marker) {
        if (marker > top_) throw std::invalid_argument("marker is above the top of the stack");
        top_ = marker;
    }

    // capacity and live are in bytes for a stack.
    engine::memory::MemoryStats stats() const noexcept {
        engine::memory::MemoryStats s;
        s.capacity = capacity_;
        s.bytesReserved = capacity_;
        s.live = top_;
        s.peak = peak_;
        s.allocations = allocations_;
        s.failedAllocations = failed_;
        return s;
    }

private:
    static constexpr std::size_t kBaseAlignment = 64;  // one cache line
    struct Release {
        void operator()(unsigned char* p) const noexcept { ::operator delete(p, std::align_val_t{kBaseAlignment}); }
    };

    std::unique_ptr<unsigned char, Release> base_;
    std::size_t capacity_ = 0, top_ = 0, peak_ = 0, allocations_ = 0, failed_ = 0;
};

} // namespace arcade
