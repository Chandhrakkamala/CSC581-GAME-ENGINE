#pragma once
// Milestone 5, Section 1: the wrapper that lets a game choose, per object
// type, between the pool allocator and ordinary dynamic allocation without
// changing any other code. It reserves the memory and always returns a
// constructed, correctly aligned T* (never raw memory).
//
//   using Aliens = engine::memory::ObjectAllocator<Alien>;
//   Aliens aliens(Aliens::Mode::Pool, 64);                       // 64 reserved, fixed
//   Aliens aliens(Aliens::Mode::Pool, 64,
//                 engine::memory::PoolOptions::chunked(512));    // grows to at most 512
//   Aliens aliens(Aliens::Mode::Heap);                           // new/delete, same API
//
//   Alien* a = aliens.create(x, y);     // nullptr if a fixed pool is full
//   aliens.forEach([](Alien& a) { ... });
//   aliens.destroy(a);                  // works out pool or heap by itself
//
// Overflow::FallbackToHeap: a pool that is full (and cannot grow) hands out a
// heap object instead of failing; destroy() still works. stats().heapAllocations
// shows how often that happened, i.e. that the pool is sized too small.
//
// make() returns a std::unique_ptr whose deleter calls back into this
// allocator, for objects with one clear owner.
//
// Same threading rule as PoolAllocator: one owner thread/task per allocator.

#include "engine/memory/MemoryStats.hpp"
#include "engine/memory/PoolAllocator.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace engine::memory {

template<class T>
class ObjectAllocator {
public:
    enum class Mode { Pool, Heap };
    enum class Overflow { ReturnNull, FallbackToHeap };

    struct Deleter {
        ObjectAllocator* owner = nullptr;
        void operator()(T* object) const { if (owner) owner->destroy(object); }
    };
    using Ptr = std::unique_ptr<T, Deleter>;

    // capacity and options are required (and only used) in Pool mode.
    explicit ObjectAllocator(Mode mode, std::size_t capacity = 0, PoolOptions options = {},
                             Overflow overflow = Overflow::ReturnNull)
        : mode_(mode), overflow_(overflow) {
        if (mode_ == Mode::Pool) pool_.emplace(capacity, options);
    }

    ~ObjectAllocator() { clear(); }

    ObjectAllocator(const ObjectAllocator&) = delete;
    ObjectAllocator& operator=(const ObjectAllocator&) = delete;

    template<class... Args>
    T* create(Args&&... args) {
        if (pool_) {
            if (T* object = pool_->create(std::forward<Args>(args)...)) return object;
            if (overflow_ == Overflow::ReturnNull) return nullptr;
        }
        return createOnHeap(std::forward<Args>(args)...);
    }

    template<class... Args>
    Ptr make(Args&&... args) {
        return Ptr(create(std::forward<Args>(args)...), Deleter{this});
    }

    // Destroys an object from either source. Throws if it came from neither.
    void destroy(T* object) {
        if (!object) return;
        if (pool_ && pool_->owns(object)) {
            pool_->destroy(object);
            return;
        }
        const auto it = heapIndex_.find(object);
        if (it == heapIndex_.end()) {
            throw std::invalid_argument("ObjectAllocator::destroy: object not owned by this allocator");
        }
        // Swap-and-pop keeps the heap list compact.
        const std::size_t index = it->second;
        T* last = heapObjects_.back();
        heapObjects_[index] = last;
        heapIndex_[last] = index;
        heapObjects_.pop_back();
        heapIndex_.erase(object);
        delete object;
        --heapStats_.heapLive;
        ++heapStats_.frees;
    }

    void clear() {
        if (pool_) pool_->clear();
        for (T* object : heapObjects_) delete object;
        heapStats_.frees += heapObjects_.size();
        heapObjects_.clear();
        heapIndex_.clear();
        heapStats_.heapLive = 0;
    }

    // Pool objects first (chunk/slot order), then heap objects. Destroying
    // the visited object inside `fn` is allowed.
    template<class Fn>
    void forEach(Fn&& fn) {
        if (pool_) pool_->forEach(fn);
        // Backwards: destroy() moves the last element into the freed index,
        // and the last element has already been visited.
        for (std::size_t i = heapObjects_.size(); i-- > 0;) {
            if (i < heapObjects_.size()) fn(*heapObjects_[i]);
        }
    }

    bool owns(const T* object) const {
        if (!object) return false;
        if (pool_ && pool_->isLive(object)) return true;
        return heapIndex_.count(const_cast<T*>(object)) != 0;
    }

    Mode mode() const noexcept { return mode_; }
    std::size_t size() const noexcept {
        return (pool_ ? pool_->size() : 0) + heapObjects_.size();
    }
    // Pool counters merged with heap counters.
    MemoryStats stats() const {
        MemoryStats s = pool_ ? pool_->stats() : MemoryStats{};
        s.heapLive = heapStats_.heapLive;
        s.heapAllocations = heapStats_.heapAllocations;
        s.frees += heapStats_.frees;
        return s;
    }
    // Direct pool access (handles, reserve), nullptr in Heap mode.
    PoolAllocator<T>* pool() noexcept { return pool_ ? &*pool_ : nullptr; }

private:
    template<class... Args>
    T* createOnHeap(Args&&... args) {
        T* object = new T(std::forward<Args>(args)...);
        heapIndex_.emplace(object, heapObjects_.size());
        heapObjects_.push_back(object);
        ++heapStats_.heapLive;
        ++heapStats_.heapAllocations;
        return object;
    }

    Mode mode_;
    Overflow overflow_;
    std::optional<PoolAllocator<T>> pool_;
    std::vector<T*> heapObjects_;
    std::unordered_map<T*, std::size_t> heapIndex_;
    MemoryStats heapStats_;
};

} // namespace engine::memory
