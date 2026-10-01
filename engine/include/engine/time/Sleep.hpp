#pragma once
#include <cstdint>

namespace engine::time {

// Sleeps for about `nanoseconds`, accurately even for short waits.
//
// On Windows, std::this_thread::sleep_for can round short sleeps up to the
// system timer tick (~15.6 ms by default), which would cap a loop that sleeps
// 1 ms at ~64 iterations per second. This uses a high-resolution waitable
// timer instead (Windows 10 1803+), which wakes within about half a
// millisecond regardless of the system timer setting.
// Elsewhere it is std::this_thread::sleep_for.
void preciseSleep(int64_t nanoseconds);

} // namespace engine::time
