#pragma once
#include "engine/time/FrameTiming.hpp"
#include "engine/time/Timeline.hpp"

#include <atomic>
#include <cstdint>
#include <functional>

namespace engine {

// Game loop without a window, for dedicated servers (Project 2, Section 2).
// Uses the same real/game timelines as Engine, and frame rate governing so the
// loop does not spin a CPU core at 100% (a server has no rendering to slow it).
class HeadlessLoop {
public:
    explicit HeadlessLoop(int tickRateHz = 60);

    // Calls tick(dt seconds, game time in microseconds) once per tick until
    // stop() is called. stop() may be called from any thread.
    void run(const std::function<void(float, int64_t)>& tick);
    void stop() noexcept { running_ = false; }
    bool isRunning() const noexcept { return running_; }

    time::Timeline& realTimeline() noexcept { return realTime_; }
    time::Timeline& gameTimeline() noexcept { return gameTime_; }

private:
    time::Timeline realTime_;
    time::Timeline gameTime_;
    time::FrameGovernor governor_;
    std::atomic<bool> running_{false};
};

} // namespace engine
