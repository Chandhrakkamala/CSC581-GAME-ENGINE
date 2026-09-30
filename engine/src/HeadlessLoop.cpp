#include "engine/HeadlessLoop.hpp"

namespace engine {

HeadlessLoop::HeadlessLoop(int tickRateHz)
    : realTime_(time::systemClock()),
      gameTime_(realTime_, time::kGameTicAtNormalSpeed),
      governor_(realTime_, tickRateHz) {}

void HeadlessLoop::run(const std::function<void(float, int64_t)>& tick) {
    running_ = true;
    int64_t previous = gameTime_.getTime();
    while (running_) {
        const int64_t now = gameTime_.getTime();
        float dt = time::gameUnitsToSeconds(now - previous);
        previous = now;
        if (dt > 0.1f) dt = 0.1f;

        tick(dt, now);
        governor_.waitForNextFrame();
    }
}

} // namespace engine
