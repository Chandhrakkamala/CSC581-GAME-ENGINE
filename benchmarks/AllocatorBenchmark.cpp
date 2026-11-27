// Milestone 5: heap vs fixed pool vs chunked pool, for the writeup.
//
// Bullet-hell style workload: every "frame" spawns a burst of projectiles and
// retires the oldest, with the live count hovering near `capacity`; every
// `spikeEvery` frames a boss attack briefly doubles the live count. The same
// ObjectAllocator code runs in all three configurations, so the only thing
// that changes is where the memory comes from:
//   heap     new/delete per object
//   fixed    PoolAllocator, capacity reserved up front, spills to the heap
//            during spikes (Overflow::FallbackToHeap)
//   chunked  PoolAllocator starting at capacity/4, growing by capacity/4,
//            releasing empty chunks after the spike
//
//   ./allocator_benchmark [frames] [capacity] [trials]
// Prints one CSV-friendly line per mode and trial.
#include "engine/memory/ObjectAllocator.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>

namespace {
struct Projectile {
    float x, y, vx, vy;
    float lifetime;
    std::uint32_t owner;
    Projectile(float px, float py, float pvx, float pvy)
        : x(px), y(py), vx(pvx), vy(pvy), lifetime(2.0f), owner(0) {}
};

using Alloc = engine::memory::ObjectAllocator<Projectile>;
using engine::memory::PoolOptions;

struct Result {
    double churnMs = 0, iterateMs = 0;
    std::size_t peakLive = 0, heapAllocations = 0, chunksAllocated = 0, chunksReclaimed = 0;
    std::size_t peakBytes = 0, endBytes = 0;
};

Result run(const char* mode, int frames, std::size_t capacity) {
    const std::string m = mode;
    Alloc alloc = m == "heap" ? Alloc(Alloc::Mode::Heap)
                : m == "fixed" ? Alloc(Alloc::Mode::Pool, capacity, PoolOptions::fixed(),
                                       Alloc::Overflow::FallbackToHeap)
                               : Alloc(Alloc::Mode::Pool, capacity / 4,
                                       PoolOptions::chunked(capacity * 4, true, capacity / 4));
    std::deque<Projectile*> order;   // oldest first
    Result r;
    float checksum = 0;
    const int spikeEvery = 500, spikeLength = 60;
    using clock = std::chrono::steady_clock;
    for (int f = 0; f < frames; ++f) {
        const bool spike = f % spikeEvery < spikeLength;
        const std::size_t target = spike ? capacity * 2 : capacity * 9 / 10;
        auto t0 = clock::now();
        const int burst = 32 + (f * 7) % 32;
        for (int i = 0; i < burst; ++i) {
            if (Projectile* p = alloc.create(float(i), float(f), 1.0f, -2.0f)) order.push_back(p);
        }
        while (order.size() > target) {
            alloc.destroy(order.front());
            order.pop_front();
        }
        auto t1 = clock::now();
        alloc.forEach([&](Projectile& p) { p.x += p.vx; p.y += p.vy; checksum += p.y; });
        auto t2 = clock::now();
        r.churnMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
        r.iterateMs += std::chrono::duration<double, std::milli>(t2 - t1).count();
        r.peakLive = std::max(r.peakLive, order.size());
        const auto s = alloc.stats();
        const std::size_t bytes = s.bytesReserved + s.heapLive * sizeof(Projectile);
        r.peakBytes = std::max(r.peakBytes, bytes);
    }
    if (checksum == 1.2345f) std::puts("");   // keep the work observable
    const auto s = alloc.stats();
    r.heapAllocations = s.heapAllocations;
    r.chunksAllocated = s.chunksAllocated;
    r.chunksReclaimed = s.chunksReclaimed;
    r.endBytes = s.bytesReserved + s.heapLive * sizeof(Projectile);
    return r;
}
} // namespace

int main(int argc, char** argv) {
    const int frames = argc > 1 ? std::atoi(argv[1]) : 20000;
    const std::size_t capacity = argc > 2 ? std::strtoul(argv[2], nullptr, 10) : 4096;
    const int trials = argc > 3 ? std::atoi(argv[3]) : 3;
    std::printf("# frames=%d capacity=%zu sizeof(Projectile)=%zu slot=%zu bytes\n", frames, capacity,
                sizeof(Projectile), engine::memory::PoolAllocator<Projectile>::slotSize());
    std::printf("mode,trial,create_destroy_ms,iterate_ms,heap_allocations,chunks_allocated,"
                "chunks_reclaimed,peak_live,peak_kb,end_kb\n");
    for (int trial = 0; trial < trials; ++trial) {
        for (const char* mode : {"heap", "fixed", "chunked"}) {
            const Result r = run(mode, frames, capacity);
            std::printf("%s,%d,%.2f,%.2f,%zu,%zu,%zu,%zu,%.1f,%.1f\n", mode, trial, r.churnMs, r.iterateMs,
                        r.heapAllocations, r.chunksAllocated, r.chunksReclaimed, r.peakLive,
                        r.peakBytes / 1024.0, r.endBytes / 1024.0);
        }
    }
    return 0;
}
