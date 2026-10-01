#pragma once
#include "engine/time/Timeline.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>

namespace engine::time {

// Game time is measured in microseconds: at 1.0x, one game unit is 1000 real
// nanoseconds. This makes the required speeds exact integer tics:
//   0.5x -> 2000,  1.0x -> 1000,  2.0x -> 500.
constexpr int64_t kGameTicAtNormalSpeed = 1000;
constexpr int64_t kGameUnitsPerSecond = 1'000'000;

// Converts a speed multiplier to a game-time tic (bigger tic = slower time).
// Accepts 0.25x to 4.0x.
int64_t ticForScale(double scale);
double scaleForTic(int64_t tic);

inline float gameUnitsToSeconds(int64_t units) {
    return static_cast<float>(units) / static_cast<float>(kGameUnitsPerSecond);
}

// Moving average of the last `window` frame deltas (Lecture 06). A large
// window resists spikes but adapts slowly to real load changes; a small one
// adapts quickly but lets more of a spike through. Window 1 = no smoothing.
class DeltaSmoother {
public:
    explicit DeltaSmoother(std::size_t window = 1);
    int64_t push(int64_t delta);   // returns the smoothed delta
    void setWindow(std::size_t window);
    void reset();

private:
    std::size_t window_;
    std::deque<int64_t> deltas_;
    int64_t sum_ = 0;
};

// Frame rate governing (Lecture 06): a "do not exceed" rate. If a frame
// finishes early, wait until the next frame is due; if it is only slightly
// early (within `toleranceNs`), continue immediately. If the loop falls far
// behind (a spike), the schedule resets instead of racing to catch up.
// Uses the real-time timeline so pausing or scaling game time never changes
// how fast the loop itself runs.
class FrameGovernor {
public:
    FrameGovernor(Timeline& realTime, int targetHz, int64_t toleranceNs = 200'000);
    void setTargetHz(int targetHz);  // 0 = unlimited
    void waitForNextFrame();

private:
    Timeline& realTime_;
    int64_t frameNs_ = 0;
    int64_t toleranceNs_;
    int64_t nextFrameNs_ = 0;
};

} // namespace engine::time
