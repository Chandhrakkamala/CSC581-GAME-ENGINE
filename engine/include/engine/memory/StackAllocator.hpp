#pragma once
// Milestone 5, Section 1 (extra): stack allocator (Memory lecture, slides 5-6).
//
// One block is reserved up front. Allocating moves a "top" offset up; memory
// is released only by rolling the top back to a marker, so it can never
// fragment. Typical uses: per-frame scratch lists (clear() every frame) and
// per-level data (marker taken when the level loads, freed when it unloads).
//
// No destructors run on rollback, so make<T>() only accepts trivially
// destructible types.

#include "engine/memory/MemoryStats.hpp"

#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

namespace engine::memory {

class StackAllocator {
public:
    using Marker = std::size_t;   // the offset of the stack top

    explicit StackAllocator(std::size_t stackSizeBytes);
    ~StackAllocator();
    StackAllocator(const StackAllocator&) = delete;
    StackAllocator& operator=(const StackAllocator&) = delete;

    // Allocates `bytes` from the stack top, aligned to `alignment`.
    // Returns nullptr when the stack is full.
    void* alloc(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t));

    template<class T, class... Args>
    T* make(Args&&... args) {
        static_assert(std::is_trivially_destructible_v<T>,
                      "StackAllocator never runs destructors; use a pool for this type");
        void* memory = alloc(sizeof(T), alignof(T));
        return memory ? ::new (memory) T(std::forward<Args>(args)...) : nullptr;
    }

    // Uninitialized array of `count` T (trivially destructible T only).
    template<class T>
    T* makeArray(std::size_t count) {
        static_assert(std::is_trivially_destructible_v<T>,
                      "StackAllocator never runs destructors; use a pool for this type");
        return static_cast<T*>(alloc(sizeof(T) * count, alignof(T)));
    }

    Marker getMarker() const noexcept { return top_; }
    // Rolls the stack back to a previous marker (everything above is freed).
    void freeToMarker(Marker marker);
    void clear() noexcept { top_ = 0; }

    std::size_t used() const noexcept { return top_; }
    std::size_t capacity() const noexcept { return size_; }
    std::size_t highWater() const noexcept { return highWater_; }
    MemoryStats stats() const noexcept;

private:
    unsigned char* base_ = nullptr;
    std::size_t size_ = 0;
    std::size_t top_ = 0;
    std::size_t highWater_ = 0;
    std::size_t allocations_ = 0;
    std::size_t failures_ = 0;
};

} // namespace engine::memory
