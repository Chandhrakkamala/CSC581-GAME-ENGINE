#include "engine/time/Sleep.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#else
#include <chrono>
#include <thread>
#endif

namespace engine::time {

#ifdef _WIN32

namespace {
// One timer per thread, created on first use and closed when the thread ends.
struct ThreadTimer {
    HANDLE handle = nullptr;
    ThreadTimer() {
        handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS);
        if (!handle) {  // older Windows: fall back to a normal waitable timer
            handle = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
        }
    }
    ~ThreadTimer() {
        if (handle) CloseHandle(handle);
    }
};
}

void preciseSleep(int64_t nanoseconds) {
    if (nanoseconds <= 0) return;
    thread_local ThreadTimer timer;
    if (timer.handle) {
        LARGE_INTEGER due;
        const int64_t units = nanoseconds / 100;         // 100 ns units
        due.QuadPart = -(units > 0 ? units : 1);         // negative = relative time
        if (SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE)) {
            WaitForSingleObject(timer.handle, INFINITE);
            return;
        }
    }
    Sleep(static_cast<DWORD>((nanoseconds + 999'999) / 1'000'000));
}

#else

void preciseSleep(int64_t nanoseconds) {
    if (nanoseconds > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(nanoseconds));
}

#endif

} // namespace engine::time
