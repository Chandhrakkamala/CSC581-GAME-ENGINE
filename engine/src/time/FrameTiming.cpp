#include "engine/time/FrameTiming.hpp"
#include "engine/time/Sleep.hpp"

#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace engine::time {

int64_t ticForScale(double scale) {
    if (!(scale >= 0.25 && scale <= 4.0)) {
        throw std::invalid_argument("Time scale must be between 0.25 and 4.0.");
    }
    return static_cast<int64_t>(std::llround(static_cast<double>(kGameTicAtNormalSpeed) / scale));
}

double scaleForTic(int64_t tic) {
    return static_cast<double>(kGameTicAtNormalSpeed) / static_cast<double>(tic);
}

// ---------------------------------------------------------------- DeltaSmoother

DeltaSmoother::DeltaSmoother(std::size_t window) : window_(window == 0 ? 1 : window) {}

int64_t DeltaSmoother::push(int64_t delta) {
    deltas_.push_back(delta);
    sum_ += delta;
    while (deltas_.size() > window_) {
        sum_ -= deltas_.front();
        deltas_.pop_front();
    }
    return sum_ / static_cast<int64_t>(deltas_.size());
}

void DeltaSmoother::setWindow(std::size_t window) {
    window_ = window == 0 ? 1 : window;
    while (deltas_.size() > window_) {
        sum_ -= deltas_.front();
        deltas_.pop_front();
    }
}

void DeltaSmoother::reset() {
    deltas_.clear();
    sum_ = 0;
}

// ---------------------------------------------------------------- FrameGovernor

FrameGovernor::FrameGovernor(Timeline& realTime, int targetHz, int64_t toleranceNs)
    : realTime_(realTime), toleranceNs_(toleranceNs) {
    setTargetHz(targetHz);
    nextFrameNs_ = realTime_.getTime() + frameNs_;
}

void FrameGovernor::setTargetHz(int targetHz) {
    frameNs_ = targetHz > 0 ? 1'000'000'000LL / targetHz : 0;
}

void FrameGovernor::waitForNextFrame() {
    if (frameNs_ == 0) return;

    const int64_t now = realTime_.getTime();
    const int64_t early = nextFrameNs_ - now;
    if (early > toleranceNs_) {
        preciseSleep(early);
    }

    // Schedule the next frame. If we fell more than a frame behind (a spike),
    // restart the schedule from now rather than running several frames
    // back-to-back to catch up.
    nextFrameNs_ += frameNs_;
    const int64_t after = realTime_.getTime();
    if (after - nextFrameNs_ > frameNs_) nextFrameNs_ = after + frameNs_;
}

} // namespace engine::time
