#pragma once
// Milestone 5, Section 1: type-specific pool allocator (Memory lecture, slide 7).
//
//   PoolAllocator<Bullet> bullets(256);           // type + number of objects,
//                                                  // memory reserved right now
//   Bullet* b = bullets.create(x, y, vx, vy);     // placement new, O(1)
//   bullets.destroy(b);                            // explicit ~Bullet(), O(1)
//   auto owned = bullets.make(x, y, vx, vy);      // std::unique_ptr that gives
//                                                  // the slot back when dropped
//
// Games use this class directly: it reserves the memory and always returns a
// constructed, correctly aligned T* (never raw memory). All game-object memory
// comes from pools; there is no new/delete path per object.
//
// FIXED (default, the assignment's requirement). The designer names the type
// and the number of objects; one aligned block for exactly that many is
// reserved in the constructor and never changes. A full pool refuses
// (create() returns nullptr), so memory use and allocation cost are known in
// advance.
//
// CHUNKED (optional). For types whose peak count is hard to predict:
//
//   PoolAllocator<Particle> fx(512, PoolOptions::chunked(/*max*/ 4096, /*reclaim*/ true));
//
// The first `capacity` slots are still reserved up front (chunk 0). When every
// slot is in use, another chunk of `growBy` slots is added, never exceeding
// `maxObjects`. Chunks never move, so pointers to live objects stay valid when
// the pool grows. With reclaimEmptyChunks, a grown chunk that becomes
// completely empty is released, except that one empty chunk is always kept as
// a spare so a count hovering at a chunk boundary does not allocate and free
// every frame. Chunk 0 (the designer's reservation) is never released.
//
// How it works:
//  * Alignment: a chunk is `new Slot[count]`. Slot is a union declared
//    alignas(T), and since C++17 `new` of an over-aligned type uses the aligned
//    allocation function by itself, so the chunk start is aligned for T with any
//    power-of-two alignment. A type's size is always a multiple of its
//    alignment, and a chunk holds nothing but slots (no header), so every slot
//    in it is aligned too. Creating the array constructs no T: Slot is raw
//    bytes; objects are built later with placement new.
//    (The first version used the lecture's manual over-allocate-and-shift
//    technique, kept in Alignment.hpp; see docs/MILESTONE5_ENGINE_DESIGN.md.)
//  * Free lists: each chunk threads its own free slots through the slots
//    themselves (a free slot stores the index of the next free slot). The pool
//    keeps the set of chunks that have a free slot and always fills the lowest
//    one first, so objects concentrate in early chunks and later ones can empty.
//  * Pointer -> slot: chunk address ranges are kept sorted, so destroy(T*) finds
//    the chunk by binary search (one chunk in Fixed mode).
//  * Handles {chunk, slot, generation}: a slot's generation changes whenever its
//    object is destroyed, and a reclaimed chunk restarts above every generation
//    it used before, so a stale handle resolves to nullptr, never to a newer
//    object that happens to occupy the same memory.
//
// Threading: not thread-safe, by design (same rule as EventManager). A pool
// belongs to one FrameScheduler task; give each task its own pool rather than
// sharing one behind a lock.
//
// Event payloads, replays and network messages must carry IDs or Handles,
// never T*: freed slots are reused immediately, so a stale pointer would point
// at a different, live object.

#include "engine/memory/MemoryStats.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace engine::memory {

enum class Growth { Fixed, Chunked };

struct PoolOptions {
    Growth growth = Growth::Fixed;
    std::size_t growBy = 0;          // slots per added chunk; 0 = the initial capacity
    std::size_t maxObjects = 0;      // Chunked: total slot limit; 0 = no limit
    bool reclaimEmptyChunks = false; // Chunked: release grown chunks that empty out

    static PoolOptions fixed() { return {}; }
    static PoolOptions chunked(std::size_t maxObjects = 0, bool reclaimEmptyChunks = false,
                               std::size_t growBy = 0) {
        PoolOptions o;
        o.growth = Growth::Chunked;
        o.maxObjects = maxObjects;
        o.reclaimEmptyChunks = reclaimEmptyChunks;
        o.growBy = growBy;
        return o;
    }
};

struct PoolHandle {
    static constexpr std::uint32_t kInvalid = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t chunk = kInvalid;
    std::uint32_t slot = kInvalid;
    std::uint32_t generation = 0;
    explicit operator bool() const noexcept { return chunk != kInvalid; }
    friend bool operator==(PoolHandle a, PoolHandle b) noexcept {
        return a.chunk == b.chunk && a.slot == b.slot && a.generation == b.generation;
    }
    friend bool operator!=(PoolHandle a, PoolHandle b) noexcept { return !(a == b); }
};

template<class T>
class PoolAllocator {
public:
    using Handle = PoolHandle;
    // Owning pointer whose deleter returns the object to this pool.
    struct Deleter {
        PoolAllocator* pool = nullptr;
        void operator()(T* object) const { if (pool) pool->destroy(object); }
    };
    using Ptr = std::unique_ptr<T, Deleter>;
    static constexpr std::uint32_t kInvalid = PoolHandle::kInvalid;

    explicit PoolAllocator(std::size_t capacity, PoolOptions options = {})
        : options_(options) {
        if (capacity == 0) throw std::invalid_argument("Pool capacity must be positive");
        if (capacity >= kInvalid) throw std::invalid_argument("Pool capacity too large");
        if (options_.growBy == 0) options_.growBy = capacity;
        if (options_.growBy >= kInvalid) throw std::invalid_argument("Pool chunk too large");
        if (options_.growth == Growth::Chunked && options_.maxObjects != 0 && options_.maxObjects < capacity) {
            throw std::invalid_argument("maxObjects is smaller than the initial capacity");
        }
        addChunk(static_cast<std::uint32_t>(capacity));   // the designer's reservation
    }

    ~PoolAllocator() {
        destroyAll();
        for (auto& chunk : chunks_) delete[] chunk.slots;
    }

    PoolAllocator(const PoolAllocator&) = delete;
    PoolAllocator& operator=(const PoolAllocator&) = delete;
    PoolAllocator(PoolAllocator&&) = delete;
    PoolAllocator& operator=(PoolAllocator&&) = delete;

    // Constructs a T in a free slot, growing first if allowed. Returns nullptr
    // when the pool is full and cannot grow (the caller decides what to do).
    template<class... Args>
    T* create(Args&&... args) {
        if (available_.empty() && !grow()) {
            ++stats_.failedAllocations;
            return nullptr;
        }
        const std::uint32_t id = *available_.begin();
        Chunk& chunk = chunks_[id];
        const std::uint32_t index = chunk.freeHead;
        Slot& slot = chunk.slots[index];
        const std::uint32_t next = slot.nextFree;
        // Construct first: if T's constructor throws, the slot stays free.
        T* object = ::new (static_cast<void*>(slot.storage)) T(std::forward<Args>(args)...);
        chunk.freeHead = next;
        chunk.alive[index] = 1;
        ++chunk.live;
        if (chunk.freeHead == kInvalid) available_.erase(id);
        ++stats_.live;
        ++stats_.allocations;
        stats_.peak = std::max(stats_.peak, stats_.live);
        return object;
    }

    // create() wrapped in a std::unique_ptr, for objects with one clear owner:
    // the slot is returned automatically when the pointer goes away. Empty
    // when the pool is full and cannot grow. The pool must outlive it.
    template<class... Args>
    Ptr make(Args&&... args) {
        return Ptr(create(std::forward<Args>(args)...), Deleter{this});
    }

    // Runs ~T() and returns the slot. Throws on a pointer this pool does not
    // own or on a double free.
    void destroy(T* object) {
        if (!object) return;
        const Location at = locate(object);
        if (!at || !chunks_[at.chunk].alive[at.slot]) {
            throw std::invalid_argument("PoolAllocator::destroy: pointer not live in this pool");
        }
        object->~T();
        release(at.chunk, at.slot);
    }

    bool destroy(Handle handle) {
        T* object = resolve(handle);
        if (!object) return false;
        destroy(object);
        return true;
    }

    // Destroys every live object (e.g. when a level ends).
    void clear() {
        destroyAll();
        sweepEmptyChunks();
    }

    // Chunked only: grow now (e.g. while a level loads) so that `objects`
    // slots exist without growing during play. Returns false if the limit
    // does not allow it.
    bool reserve(std::size_t objects) {
        while (totalSlots_ < objects) if (!grow()) return false;
        return true;
    }

    // ---- handles -------------------------------------------------------------
    Handle handleOf(const T* object) const {
        const Location at = locate(object);
        if (!at || !chunks_[at.chunk].alive[at.slot]) return {};
        return Handle{at.chunk, at.slot, chunks_[at.chunk].generation[at.slot]};
    }
    T* resolve(Handle handle) const {
        if (!handle || handle.chunk >= chunks_.size()) return nullptr;
        const Chunk& chunk = chunks_[handle.chunk];
        if (!chunk.slots || handle.slot >= chunk.slotCount) return nullptr;
        if (!chunk.alive[handle.slot] || chunk.generation[handle.slot] != handle.generation) return nullptr;
        return objectAt(handle.chunk, handle.slot);
    }

    // ---- queries ---------------------------------------------------------------
    // True when the address lies inside one of this pool's chunks.
    bool owns(const void* p) const { return findChunk(p) != kInvalid; }
    bool isLive(const T* object) const {
        const Location at = locate(object);
        return at && chunks_[at.chunk].alive[at.slot];
    }

    // Visits live objects chunk by chunk, slot by slot (deterministic, so
    // replays iterate in the same order). Destroying the visited object is
    // allowed; objects created during the visit may or may not be visited.
    // Chunks are not released until the visit ends.
    template<class Fn>
    void forEach(Fn&& fn) {
        IterationGuard guard(*this);
        const std::size_t chunkCount = chunks_.size();
        for (std::size_t c = 0; c < chunkCount; ++c) {
            for (std::uint32_t s = 0; s < chunks_[c].slotCount; ++s) {
                if (chunks_[c].slots && chunks_[c].alive[s]) fn(*objectAt(c, s));
            }
        }
    }
    template<class Fn>
    void forEach(Fn&& fn) const {
        for (std::size_t c = 0; c < chunks_.size(); ++c) {
            for (std::uint32_t s = 0; s < chunks_[c].slotCount; ++s) {
                if (chunks_[c].slots && chunks_[c].alive[s]) fn(static_cast<const T&>(*objectAt(c, s)));
            }
        }
    }

    std::size_t capacity() const noexcept { return totalSlots_; }   // slots reserved now
    std::size_t size() const noexcept { return stats_.live; }
    std::size_t available() const noexcept { return totalSlots_ - stats_.live; }
    bool full() const noexcept { return available_.empty(); }         // without growing
    std::size_t chunkCount() const noexcept { return stats_.chunks; }
    const PoolOptions& options() const noexcept { return options_; }
    const MemoryStats& stats() const noexcept { return stats_; }
    static constexpr std::size_t slotSize() noexcept { return sizeof(Slot); }

private:
    // A slot is either a T or, while free, the index of the next free slot in
    // its chunk. sizeof/alignof follow T, so the array keeps T aligned.
    union Slot {
        alignas(T) unsigned char storage[sizeof(T)];
        std::uint32_t nextFree;
    };

    struct Chunk {
        Slot* slots = nullptr;                 // nullptr once reclaimed
        std::uint32_t slotCount = 0;
        std::uint32_t freeHead = kInvalid;
        std::uint32_t live = 0;
        std::uint32_t nextGeneration = 0;      // generations restart above this after reclaim
        std::vector<std::uint32_t> generation;
        std::vector<std::uint8_t> alive;
    };

    struct Location {
        std::uint32_t chunk = kInvalid, slot = kInvalid;
        explicit operator bool() const noexcept { return chunk != kInvalid; }
    };

    struct Range { const unsigned char* begin; const unsigned char* end; std::uint32_t chunk; };

    // Holds back chunk reclamation while forEach runs (a visited chunk must
    // not be freed under the loop), then catches up.
    struct IterationGuard {
        PoolAllocator& pool;
        explicit IterationGuard(PoolAllocator& p) : pool(p) { ++pool.iterating_; }
        ~IterationGuard() { if (--pool.iterating_ == 0) pool.sweepEmptyChunks(); }
    };

    T* objectAt(std::size_t chunk, std::uint32_t slot) const {
        return std::launder(reinterpret_cast<T*>(chunks_[chunk].slots[slot].storage));
    }

    std::uint32_t findChunk(const void* p) const {
        if (!p || ranges_.empty()) return kInvalid;
        const auto* address = static_cast<const unsigned char*>(p);
        auto it = std::upper_bound(ranges_.begin(), ranges_.end(), address,
                                   [](const unsigned char* a, const Range& r) { return a < r.begin; });
        if (it == ranges_.begin()) return kInvalid;
        --it;
        return address < it->end ? it->chunk : kInvalid;
    }

    Location locate(const void* p) const {
        const std::uint32_t id = findChunk(p);
        if (id == kInvalid) return {};
        const auto offset = static_cast<const unsigned char*>(p) -
                            reinterpret_cast<const unsigned char*>(chunks_[id].slots);
        if (offset % sizeof(Slot) != 0) return {};
        return Location{id, static_cast<std::uint32_t>(offset / sizeof(Slot))};
    }

    // Allocates a chunk of `slotCount` slots, reusing a reclaimed chunk id if
    // there is one (so ids, and the handles that name them, stay small).
    void addChunk(std::uint32_t slotCount) {
        std::uint32_t id = kInvalid;
        for (std::uint32_t i = 0; i < chunks_.size(); ++i) {
            if (!chunks_[i].slots) { id = i; break; }
        }
        if (id == kInvalid) {
            id = static_cast<std::uint32_t>(chunks_.size());
            chunks_.emplace_back();
        }
        Chunk& chunk = chunks_[id];
        chunk.slots = new Slot[slotCount];   // aligned for T; constructs no T
        chunk.slotCount = slotCount;
        chunk.live = 0;
        chunk.generation.assign(slotCount, chunk.nextGeneration);
        chunk.alive.assign(slotCount, 0);
        for (std::uint32_t i = 0; i < slotCount; ++i) {
            chunk.slots[i].nextFree = (i + 1 < slotCount) ? i + 1 : kInvalid;
        }
        chunk.freeHead = 0;

        const auto* begin = reinterpret_cast<const unsigned char*>(chunk.slots);
        Range range{begin, begin + sizeof(Slot) * slotCount, id};
        ranges_.insert(std::upper_bound(ranges_.begin(), ranges_.end(), range,
                                        [](const Range& a, const Range& b) { return a.begin < b.begin; }),
                       range);
        available_.insert(id);
        totalSlots_ += slotCount;
        ++stats_.chunks;
        ++stats_.chunksAllocated;
        stats_.capacity = totalSlots_;
        stats_.bytesReserved += sizeof(Slot) * slotCount;
    }

    bool grow() {
        if (options_.growth != Growth::Chunked) return false;
        std::size_t count = options_.growBy;
        if (options_.maxObjects != 0) {
            if (totalSlots_ >= options_.maxObjects) return false;
            count = std::min(count, options_.maxObjects - totalSlots_);
        }
        addChunk(static_cast<std::uint32_t>(count));
        return true;
    }

    void release(std::uint32_t id, std::uint32_t index) {
        Chunk& chunk = chunks_[id];
        const bool wasFull = chunk.freeHead == kInvalid;
        chunk.alive[index] = 0;
        ++chunk.generation[index];                 // outstanding handles now fail
        chunk.nextGeneration = std::max(chunk.nextGeneration, chunk.generation[index] + 1);
        chunk.slots[index].nextFree = chunk.freeHead;
        chunk.freeHead = index;
        --chunk.live;
        if (wasFull) available_.insert(id);
        --stats_.live;
        ++stats_.frees;
        if (chunk.live == 0 && iterating_ == 0) sweepEmptyChunks();
    }

    // Releases empty grown chunks, keeping one empty chunk (any, including
    // chunk 0) as a spare. Newest chunks go first.
    void sweepEmptyChunks() {
        if (!options_.reclaimEmptyChunks || options_.growth != Growth::Chunked || iterating_ != 0) return;
        std::size_t empty = 0;
        for (const auto& chunk : chunks_) if (chunk.slots && chunk.live == 0) ++empty;
        for (std::size_t i = chunks_.size(); i-- > 1 && empty > 1;) {   // never chunk 0
            if (chunks_[i].slots && chunks_[i].live == 0) {
                reclaim(static_cast<std::uint32_t>(i));
                --empty;
            }
        }
    }

    void reclaim(std::uint32_t id) {
        Chunk& chunk = chunks_[id];
        const auto* begin = reinterpret_cast<const unsigned char*>(chunk.slots);
        ranges_.erase(std::find_if(ranges_.begin(), ranges_.end(),
                                   [&](const Range& r) { return r.begin == begin; }));
        available_.erase(id);
        delete[] chunk.slots;
        chunk.slots = nullptr;
        totalSlots_ -= chunk.slotCount;
        stats_.bytesReserved -= sizeof(Slot) * chunk.slotCount;
        chunk.slotCount = 0;
        chunk.freeHead = kInvalid;
        chunk.generation.clear();
        chunk.alive.clear();
        --stats_.chunks;
        ++stats_.chunksReclaimed;
        stats_.capacity = totalSlots_;
    }

    void destroyAll() {
        IterationGuard guard(*this);
        for (std::uint32_t c = 0; c < chunks_.size(); ++c) {
            for (std::uint32_t s = 0; s < chunks_[c].slotCount; ++s) {
                if (chunks_[c].slots && chunks_[c].alive[s]) {
                    objectAt(c, s)->~T();
                    release(c, s);
                }
            }
        }
    }

    PoolOptions options_;
    std::vector<Chunk> chunks_;          // index = chunk id
    std::vector<Range> ranges_;          // live chunks, sorted by address
    std::set<std::uint32_t> available_;  // chunks with a free slot, lowest id first
    std::size_t totalSlots_ = 0;
    int iterating_ = 0;
    MemoryStats stats_;
};

} // namespace engine::memory
