#pragma once
// Milestone 5, Section 1: aligned raw memory (Memory lecture, slides 8-15).
//
// The allocators below never hand the operating system's pointer straight to
// game code. They ask for `bytes + alignment` raw bytes, shift the address up
// to the next multiple of `alignment`, and remember how far they shifted in
// the byte just before the returned pointer, so freeing can find the original
// address again.

#include <cstddef>
#include <cstdint>

namespace engine::memory {

// n is a valid alignment when it is a power of two (n = 2^x).
constexpr bool isPowerOfTwo(std::size_t n) noexcept { return n != 0 && (n & (n - 1)) == 0; }

// True when n divides a (the lecture's definition of "a is n-byte aligned").
inline bool isAligned(const void* address, std::size_t n) noexcept {
    return (reinterpret_cast<std::uintptr_t>(address) & (n - 1)) == 0;
}

// The lecture's formula: o = a & (n - 1) is the distance past the previous
// aligned address; moving up by s = n - o lands on the next one. An address
// that is already aligned is returned unchanged.
constexpr std::uintptr_t alignUp(std::uintptr_t a, std::size_t n) noexcept {
    const std::uintptr_t o = a & (n - 1);
    return o == 0 ? a : a + (n - o);
}

// Largest alignment allocateAligned accepts: the shift is stored in one byte,
// so it must fit in 1..255 (an alignment of 256 would need a shift of 256).
constexpr std::size_t kMaxAlignment = 128;

// Returns `bytes` of memory aligned to `alignment` (a power of two up to
// kMaxAlignment), or throws std::bad_alloc / std::invalid_argument.
// The shift is always between 1 and alignment, so there is always at least
// one byte in front of the result to remember it in.
void* allocateAligned(std::size_t bytes, std::size_t alignment);

// Frees memory from allocateAligned. nullptr is ignored.
void freeAligned(void* aligned) noexcept;

} // namespace engine::memory
