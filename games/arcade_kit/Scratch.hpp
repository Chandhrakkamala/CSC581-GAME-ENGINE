#pragma once
// Scratch memory helpers shared by Bubble Burst and Snake, built on the
// engine's StackAllocator (Milestone 5, Section 1).
//
//     {
//         arcade::ScratchScope scope(stack);              // remember the top
//         int* queue = arcade::scratchArray<int>(stack, n);
//         ...                                             // use it
//     }                                                   // top rolled back here
#include "engine/memory/StackAllocator.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>

namespace arcade {

// Rolls a StackAllocator back to where it was when the scope began.
class ScratchScope {
public:
    explicit ScratchScope(engine::memory::StackAllocator& stack) : stack_(stack), marker_(stack.getMarker()) {}
    ~ScratchScope() { stack_.freeToMarker(marker_); }
    ScratchScope(const ScratchScope&) = delete;
    ScratchScope& operator=(const ScratchScope&) = delete;

private:
    engine::memory::StackAllocator& stack_;
    engine::memory::StackAllocator::Marker marker_;
};

// Zero-filled array of `count` T from the stack. Throws std::length_error
// when the stack is too small: a sizing bug, not a runtime condition.
template<class T>
T* scratchArray(engine::memory::StackAllocator& stack, std::size_t count) {
    T* out = stack.makeArray<T>(count);
    if (!out) throw std::length_error("scratch memory is too small for this request");
    std::fill(out, out + count, T{});
    return out;
}

} // namespace arcade
