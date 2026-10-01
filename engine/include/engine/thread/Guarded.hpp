#pragma once
#include <mutex>
#include <utility>

namespace engine::thread {

// A value shared between threads, reachable only through a mutex.
// get() returns a copy, so callers never hold a reference into shared data
// after the lock is released.
template <typename T>
class Guarded {
public:
    Guarded() = default;
    explicit Guarded(T value) : value_(std::move(value)) {}

    T get() const {
        std::lock_guard<std::mutex> lock(m_);
        return value_;
    }

    void set(T value) {
        std::lock_guard<std::mutex> lock(m_);
        value_ = std::move(value);
    }

    // Runs fn(T&) while holding the lock, for read-modify-write updates.
    template <typename Fn>
    auto with(Fn&& fn) {
        std::lock_guard<std::mutex> lock(m_);
        return fn(value_);
    }

private:
    mutable std::mutex m_;
    T value_{};
};

} // namespace engine::thread
