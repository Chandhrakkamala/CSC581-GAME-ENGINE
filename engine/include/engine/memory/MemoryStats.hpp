#pragma once
#include <cstddef>

namespace engine::memory {

// Counters every allocator keeps, for a debug HUD and for the writeup.
struct MemoryStats {
    std::size_t capacity = 0;          // objects (pool) or bytes (stack) reserved now
    std::size_t bytesReserved = 0;     // memory currently held
    std::size_t live = 0;              // objects currently alive (pool part)
    std::size_t peak = 0;              // most objects alive at once (pool part)
    std::size_t allocations = 0;       // successful creates from reserved memory
    std::size_t frees = 0;
    std::size_t failedAllocations = 0; // requests refused because memory was full
    // Chunked pools: growth and reclamation.
    std::size_t chunks = 0;            // chunks held now
    std::size_t chunksAllocated = 0;   // including the initial one
    std::size_t chunksReclaimed = 0;
    // ObjectAllocator only: objects that went to new/delete.
    std::size_t heapLive = 0;
    std::size_t heapAllocations = 0;
};

} // namespace engine::memory
