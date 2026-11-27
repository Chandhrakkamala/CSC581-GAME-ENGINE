#include "engine/memory/StackAllocator.hpp"
#include "engine/memory/Alignment.hpp"

#include <stdexcept>

namespace engine::memory {

StackAllocator::StackAllocator(std::size_t stackSizeBytes) : size_(stackSizeBytes) {
    if (stackSizeBytes == 0) throw std::invalid_argument("Stack size must be positive");
    base_ = static_cast<unsigned char*>(allocateAligned(stackSizeBytes, kMaxAlignment));
}

StackAllocator::~StackAllocator() { freeAligned(base_); }

void* StackAllocator::alloc(std::size_t bytes, std::size_t alignment) {
    if (!isPowerOfTwo(alignment) || alignment > kMaxAlignment) {
        throw std::invalid_argument("Alignment must be a power of two no larger than 128");
    }
    // The base is 128-aligned, so aligning the offset aligns the address.
    const std::size_t start = static_cast<std::size_t>(alignUp(top_, alignment));
    if (start > size_ || bytes > size_ - start) {
        ++failures_;
        return nullptr;
    }
    top_ = start + bytes;
    if (top_ > highWater_) highWater_ = top_;
    ++allocations_;
    return base_ + start;
}

void StackAllocator::freeToMarker(Marker marker) {
    if (marker > top_) throw std::invalid_argument("Marker is above the current stack top");
    top_ = marker;
}

MemoryStats StackAllocator::stats() const noexcept {
    MemoryStats s;
    s.capacity = size_;
    s.bytesReserved = size_;
    s.live = top_;
    s.peak = highWater_;
    s.allocations = allocations_;
    s.failedAllocations = failures_;
    return s;
}

} // namespace engine::memory
