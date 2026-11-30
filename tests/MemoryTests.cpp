// Milestone 5, Section 1: allocator tests.
#include "engine/memory/Alignment.hpp"
#include "engine/memory/ObjectAllocator.hpp"
#include "engine/memory/PoolAllocator.hpp"
#include "engine/memory/StackAllocator.hpp"

#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace engine::memory;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { ++failures; std::cerr << "FAIL: " << what << '\n'; }
}

// Counts live instances, to prove constructors and destructors run.
struct Tracked {
    static int alive;
    int value;
    std::string name;   // non-trivial member: destructor must really run
    explicit Tracked(int v, std::string n = "t") : value(v), name(std::move(n)) { ++alive; }
    ~Tracked() { --alive; }
};
int Tracked::alive = 0;

struct alignas(64) CacheLine { float data[16]; };
// Beyond what the old one-byte shift allowed (128).
struct alignas(256) PageAligned { double data[4]; };

struct Throws {
    explicit Throws(bool fail) { if (fail) throw std::runtime_error("ctor"); }
};

void alignment() {
    check(alignUp(0, 16) == 0, "alignUp keeps aligned address");
    check(alignUp(1, 16) == 16, "alignUp rounds 1 up to 16");
    check(alignUp(17, 8) == 24, "alignUp 17 -> 24");
    check(isPowerOfTwo(64) && !isPowerOfTwo(48), "power of two check");
    for (std::size_t n : {1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u}) {
        for (int i = 0; i < 20; ++i) {
            void* p = allocateAligned(1 + i * 7, n);
            check(isAligned(p, n), "allocateAligned honours alignment");
            static_cast<unsigned char*>(p)[0] = 0xAB;   // memory is writable
            freeAligned(p);
        }
    }
    bool threw = false;
    try { allocateAligned(8, 48); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "non power of two alignment rejected");
}

void poolBasics() {
    {
        PoolAllocator<Tracked> pool(3);
        check(pool.capacity() == 3 && pool.size() == 0, "pool starts empty");
        Tracked* a = pool.create(1, "a");
        Tracked* b = pool.create(2);
        Tracked* c = pool.create(3);
        check(a && b && c && Tracked::alive == 3, "three objects constructed");
        check(pool.full() && pool.create(4) == nullptr, "full pool returns nullptr");
        check(pool.stats().failedAllocations == 1, "failure counted");
        check(a->name == "a" && c->value == 3, "constructor arguments forwarded");
        pool.destroy(b);
        check(Tracked::alive == 2 && pool.size() == 2, "destroy runs destructor");
        Tracked* d = pool.create(5);
        check(d == b, "freed slot reused LIFO");
        check(pool.stats().peak == 3, "peak tracked");
        bool threw = false;
        Tracked outside(9);
        try { pool.destroy(&outside); } catch (const std::invalid_argument&) { threw = true; }
        check(threw, "foreign pointer rejected");
        pool.destroy(d);
        threw = false;
        try { pool.destroy(d); } catch (const std::invalid_argument&) { threw = true; }
        check(threw, "double free rejected");
    }
    check(Tracked::alive == 0, "pool destructor destroys remaining objects");
}

void poolHandles() {
    PoolAllocator<Tracked> pool(2);
    Tracked* a = pool.create(1);
    auto h = pool.handleOf(a);
    check(static_cast<bool>(h) && pool.resolve(h) == a, "handle resolves");
    pool.destroy(a);
    check(pool.resolve(h) == nullptr, "handle to destroyed object is null");
    Tracked* b = pool.create(2);
    check(b == a, "slot reused");
    check(pool.resolve(h) == nullptr, "stale handle stays null after reuse");
    check(pool.resolve(pool.handleOf(b)) == b, "new handle resolves");
    check(pool.destroy(pool.handleOf(b)) && pool.size() == 0, "destroy by handle");
}

void poolAlignmentAndIteration() {
    PoolAllocator<CacheLine> lines(10);
    std::vector<CacheLine*> all;
    while (CacheLine* p = lines.create()) all.push_back(p);
    check(all.size() == 10, "fill to capacity");
    for (auto* p : all) check(isAligned(p, 64), "over-aligned type aligned in pool");

    PoolAllocator<PageAligned> big(3, PoolOptions::chunked(9));
    for (int i = 0; i < 9; ++i) {
        PageAligned* p = big.create();
        check(p && isAligned(p, 256), "256-byte alignment in every chunk");
    }
    check(big.chunkCount() == 3, "grown chunks aligned too");

    PoolAllocator<Tracked> pool(8);
    for (int i = 0; i < 8; ++i) pool.create(i);
    int sum = 0;
    pool.forEach([&](Tracked& t) {
        sum += t.value;
        if (t.value % 2 == 0) pool.destroy(&t);   // destroy while iterating
    });
    check(sum == 28, "forEach visits all");
    check(pool.size() == 4, "destroy during forEach");
    pool.clear();
    check(pool.size() == 0 && Tracked::alive == 0, "clear destroys all");

    PoolAllocator<Throws> throwing(1);
    try { throwing.create(true); } catch (const std::runtime_error&) {}
    check(throwing.size() == 0 && throwing.create(false) != nullptr, "throwing constructor leaves slot free");
}

void objectAllocator() {
    using Alloc = ObjectAllocator<Tracked>;
    {
        Alloc pool(Alloc::Mode::Pool, 2);
        Alloc heap(Alloc::Mode::Heap);
        for (Alloc* a : {&pool, &heap}) {
            Tracked* x = a->create(1);
            Tracked* y = a->create(2);
            check(x && y && a->size() == 2, "both modes create");
            a->destroy(x);
            check(a->size() == 1 && a->owns(y) && !a->owns(x), "both modes destroy");
        }
        check(pool.create(3) && pool.create(4) == nullptr, "pool mode respects capacity");
        check(pool.stats().heapAllocations == 0 && heap.stats().heapAllocations == 2, "stats per source");
        check(pool.pool() != nullptr && heap.pool() == nullptr, "pool access only in pool mode");
        Alloc grow(Alloc::Mode::Pool, 1, PoolOptions::chunked(3));
        check(grow.create(1) && grow.create(2) && grow.create(3) && !grow.create(4), "wrapper passes chunk options");
        check(grow.stats().chunks == 3 && grow.stats().heapAllocations == 0, "growth stays in the pool");
    }
    check(Tracked::alive == 0, "allocators clean up on destruction");

    {
        Alloc spill(Alloc::Mode::Pool, 2, PoolOptions::fixed(), Alloc::Overflow::FallbackToHeap);
        std::vector<Tracked*> objects;
        for (int i = 0; i < 5; ++i) objects.push_back(spill.create(i));
        check(spill.size() == 5, "overflow falls back to heap");
        auto s = spill.stats();
        check(s.live == 2 && s.heapLive == 3 && s.heapAllocations == 3, "overflow counted");
        int visited = 0;
        spill.forEach([&](Tracked& t) { ++visited; spill.destroy(&t); });
        check(visited == 5 && spill.size() == 0, "forEach covers pool and heap, destroy inside");
    }
    {
        Alloc a(Alloc::Mode::Pool, 1);
        {
            auto owned = a.make(7);
            check(owned && a.size() == 1, "make returns owner");
        }
        check(a.size() == 0, "unique_ptr deleter returns slot");
    }
    check(Tracked::alive == 0, "no leaks");
}

void stack() {
    StackAllocator stack(256);
    auto* a = stack.make<std::int32_t>(5);
    check(a && *a == 5 && isAligned(a, alignof(std::int32_t)), "stack make");
    auto marker = stack.getMarker();
    auto* line = stack.make<CacheLine>();
    check(line && isAligned(line, 64), "stack honours alignment");
    auto* arr = stack.makeArray<float>(8);
    check(arr != nullptr, "stack array");
    check(stack.alloc(1000) == nullptr && stack.stats().failedAllocations == 1, "stack overflow returns null");
    stack.freeToMarker(marker);
    check(stack.used() == marker, "rollback to marker");
    check(stack.make<CacheLine>() == line, "memory above marker reused");
    stack.clear();
    check(stack.used() == 0 && stack.highWater() > 0, "clear keeps high water");
}

void chunkedGrowth() {
    {
        PoolAllocator<Tracked> pool(4, PoolOptions::chunked(10));
        std::vector<Tracked*> objects;
        for (int i = 0; i < 4; ++i) objects.push_back(pool.create(i));
        Tracked* first = objects[0];
        check(pool.chunkCount() == 1 && pool.capacity() == 4, "starts with the reserved chunk");
        objects.push_back(pool.create(4));
        check(objects.back() && pool.chunkCount() == 2 && pool.capacity() == 8, "grows by one chunk when full");
        check(first->value == 0 && pool.isLive(first), "growth does not move existing objects");
        for (int i = 5; i < 10; ++i) objects.push_back(pool.create(i));
        check(pool.capacity() == 10 && pool.chunkCount() == 3, "last chunk trimmed to the maximum");
        check(pool.create(99) == nullptr && pool.stats().failedAllocations == 1, "maximum is a hard limit");
        int sum = 0;
        pool.forEach([&](Tracked& t) { sum += t.value; });
        check(sum == 45, "forEach spans chunks");
        for (auto* o : objects) pool.destroy(o);
        check(pool.size() == 0 && pool.chunkCount() == 3, "no reclaim unless asked");
    }
    check(Tracked::alive == 0, "chunked pool cleans up");

    PoolAllocator<Tracked> fixed(2);
    fixed.create(1);
    fixed.create(2);
    check(fixed.create(3) == nullptr && fixed.chunkCount() == 1, "fixed pool never grows");
    check(!fixed.reserve(10), "fixed pool cannot reserve more");

    bool threw = false;
    try { PoolAllocator<Tracked> bad(8, PoolOptions::chunked(4)); } catch (const std::invalid_argument&) { threw = true; }
    check(threw, "maximum below capacity rejected");
}

void chunkedReclaim() {
    PoolAllocator<Tracked> pool(2, PoolOptions::chunked(0, true));
    std::vector<Tracked*> objects;
    for (int i = 0; i < 8; ++i) objects.push_back(pool.create(i));
    check(pool.chunkCount() == 4 && pool.capacity() == 8, "grew to four chunks");
    check(pool.stats().chunksAllocated == 4, "chunk allocations counted");

    // Empty the last two chunks: one is released, one stays as the spare.
    for (int i = 4; i < 8; ++i) pool.destroy(objects[i]);
    check(pool.chunkCount() == 3 && pool.stats().chunksReclaimed == 1, "one empty chunk kept as spare");
    // New objects fill the lowest chunk with room first.
    Tracked* again = pool.create(42);
    check(again && pool.chunkCount() == 3, "spare chunk reused without allocating");

    // Destroying everything keeps chunk 0 (the designer's reservation).
    for (int i = 0; i < 4; ++i) pool.destroy(objects[i]);
    pool.destroy(again);
    check(pool.size() == 0 && pool.chunkCount() == 1 && pool.capacity() == 2, "shrinks back to the reservation");
    check(pool.stats().bytesReserved == 2 * PoolAllocator<Tracked>::slotSize(), "reserved bytes follow chunks");

    // reserve() pre-grows (e.g. during level load).
    check(pool.reserve(6) && pool.capacity() >= 6, "reserve grows ahead of time");
}

void handlesSurviveReclaim() {
    PoolAllocator<Tracked> pool(1, PoolOptions::chunked(0, true));
    Tracked* keep = pool.create(0);           // chunk 0
    Tracked* b = pool.create(2);              // chunk 1
    Tracked* a = pool.create(1);              // chunk 2
    auto ha = pool.handleOf(a);
    pool.destroy(b);                          // chunk 1 empty: kept as the spare
    pool.destroy(a);                          // chunk 2 empty too: released (newest first)
    check(pool.chunkCount() == 2, "one of two empty chunks released");
    check(pool.resolve(ha) == nullptr, "handle to a destroyed object is null");
    // Grow again: a reclaimed chunk id is reused with new memory.
    std::vector<Tracked*> more;
    for (int i = 0; i < 4; ++i) more.push_back(pool.create(10 + i));
    check(pool.resolve(ha) == nullptr, "stale handle stays null after its chunk is recreated");
    for (auto* m : more) check(pool.resolve(pool.handleOf(m)) == m, "fresh handles resolve");
    pool.destroy(keep);

    // Destroying during forEach must not free the chunk being visited.
    PoolAllocator<Tracked> p2(1, PoolOptions::chunked(0, true));
    for (int i = 0; i < 6; ++i) p2.create(i);
    int visited = 0;
    p2.forEach([&](Tracked& t) { ++visited; p2.destroy(&t); });
    check(visited == 6 && p2.size() == 0, "destroy everything during forEach");
    check(p2.chunkCount() == 1, "reclaim catches up after the loop");
}
} // namespace

int main() {
    alignment();
    poolBasics();
    poolHandles();
    poolAlignmentAndIteration();
    chunkedGrowth();
    chunkedReclaim();
    handlesSurviveReclaim();
    objectAllocator();
    stack();
    if (failures) {
        std::cerr << failures << " memory test(s) failed\n";
        return 1;
    }
    std::cout << "memory tests passed\n";
    return 0;
}
