#include "engine/memory/Alignment.hpp"

#include <cstdlib>
#include <new>
#include <stdexcept>

namespace engine::memory {

void* allocateAligned(std::size_t bytes, std::size_t alignment) {
    if (!isPowerOfTwo(alignment) || alignment > kMaxAlignment) {
        throw std::invalid_argument("Alignment must be a power of two no larger than 128");
    }
    // Worst case shift is a full `alignment` bytes (when the raw address is
    // already aligned we still move by n, to make room for the shift byte).
    void* raw = std::malloc(bytes + alignment);
    if (!raw) throw std::bad_alloc();

    const auto a = reinterpret_cast<std::uintptr_t>(raw);
    const std::uintptr_t o = a & (alignment - 1);
    const std::uintptr_t s = alignment - o;            // 1 .. alignment
    auto* p = reinterpret_cast<unsigned char*>(a + s);
    p[-1] = static_cast<unsigned char>(s);             // remember the shift
    return p;
}

void freeAligned(void* aligned) noexcept {
    if (!aligned) return;
    auto* p = static_cast<unsigned char*>(aligned);
    const std::size_t s = p[-1];                       // recover the true start
    std::free(p - s);
}

} // namespace engine::memory
