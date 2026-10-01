#include "engine/time/Clock.hpp"

#include <stdexcept>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>  // timeBeginPeriod (winmm)
#else
#include <chrono>
#endif

namespace engine::time {

namespace {
constexpr int64_t kNanosecondsPerSecond = 1'000'000'000;
}

int64_t countsToNanoseconds(int64_t counts, int64_t frequency) {
    if (frequency <= 0) throw std::invalid_argument("Counter frequency must be positive.");
    const int64_t seconds = counts / frequency;
    const int64_t remainder = counts % frequency;
    // remainder < frequency, and real counters run far below 9.2 GHz,
    // so remainder * 1e9 stays well inside int64_t.
    return seconds * kNanosecondsPerSecond + remainder * kNanosecondsPerSecond / frequency;
}

#ifdef _WIN32

SystemClock::SystemClock() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);  // fixed at boot, cannot fail on XP+
    frequency_ = static_cast<int64_t>(frequency.QuadPart);
}

int64_t SystemClock::nowNanoseconds() const {
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return countsToNanoseconds(static_cast<int64_t>(counter.QuadPart), frequency_);
}

#else

SystemClock::SystemClock() = default;

int64_t SystemClock::nowNanoseconds() const {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

#endif

const Clock& systemClock() {
#ifdef _WIN32
    // By default Windows may round short sleeps up to ~15.6 ms, which would
    // cap loops that sleep 1 ms (network threads, frame governing) at ~64 Hz.
    // Request 1 ms timer precision once, for this process, on first use.
    static const bool precisionRequested = [] {
        timeBeginPeriod(1);
        return true;
    }();
    (void)precisionRequested;
#endif
    static const SystemClock clock;
    return clock;
}

} // namespace engine::time
