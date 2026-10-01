#pragma once
#include <atomic>
#include <cstdint>

namespace engine::time {

// Source of real time, in nanoseconds. Only differences between two readings
// are meaningful: the zero point is arbitrary and differs between processes
// and machines, so raw readings must never be sent over the network.
class Clock {
public:
    virtual ~Clock() = default;
    virtual int64_t nowNanoseconds() const = 0;
};

// Reads the operating system's high-resolution counter:
//   Windows:      QueryPerformanceCounter / QueryPerformanceFrequency
//   Linux/macOS:  std::chrono::steady_clock
// Both are backed by the CPU's constant-rate counter, but unlike reading the
// CPU cycle counter directly (__rdtsc), they report their frequency, so counts
// can be converted to nanoseconds. Nanoseconds mean the same thing on every
// device, regardless of CPU speed, turbo boost, or power-saving modes.
// A signed 64-bit nanosecond value wraps only after ~292 years.
class SystemClock final : public Clock {
public:
    SystemClock();
    int64_t nowNanoseconds() const override;

private:
    int64_t frequency_ = 0;  // counts per second (Windows only)
};

// Clock whose time is set by hand. Used by tests so timeline behavior can be
// checked exactly, without sleeping.
class ManualClock final : public Clock {
public:
    explicit ManualClock(int64_t startNanoseconds = 0) : now_(startNanoseconds) {}
    int64_t nowNanoseconds() const override { return now_.load(); }
    void set(int64_t nanoseconds) { now_.store(nanoseconds); }
    void advance(int64_t nanoseconds) { now_.fetch_add(nanoseconds); }

private:
    std::atomic<int64_t> now_;
};

// Converts a counter value to nanoseconds without overflow.
// The obvious counts * 1'000'000'000 / frequency overflows int64_t once
// counts exceeds ~9.2e9; with a 10 MHz counter that is ~15 minutes of uptime.
// Splitting into whole seconds and a remainder keeps every intermediate value
// in range for the full lifetime of the counter.
int64_t countsToNanoseconds(int64_t counts, int64_t frequency);

// Process-wide system clock, shared by all engine timelines.
const Clock& systemClock();

} // namespace engine::time
