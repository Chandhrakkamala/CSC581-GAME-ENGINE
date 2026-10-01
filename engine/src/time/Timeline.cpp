#include "engine/time/Timeline.hpp"

#include <stdexcept>

namespace engine::time {

namespace {
void requirePositiveTic(int64_t tic) {
    if (tic <= 0) throw std::invalid_argument("Timeline tic must be positive.");
}
}

Timeline::Timeline(const Clock& clock, int64_t tic) : clock_(&clock), tic_(tic) {
    requirePositiveTic(tic);
    startTime_ = anchorNow();
}

Timeline::Timeline(Timeline& anchor, int64_t tic) : anchor_(&anchor), tic_(tic) {
    requirePositiveTic(tic);
    startTime_ = anchorNow();
}

int64_t Timeline::anchorNow() const {
    return clock_ ? clock_->nowNanoseconds() : anchor_->getTime();
}

int64_t Timeline::currentAnchorTime() const {
    return paused_ ? lastPausedTime_ : anchorNow();
}

int64_t Timeline::getTime() {
    std::lock_guard<std::mutex> lock(m_);
    return offset_ + (currentAnchorTime() - startTime_ - elapsedPausedTime_) / tic_;
}

void Timeline::pause() {
    std::lock_guard<std::mutex> lock(m_);
    if (paused_) return;
    lastPausedTime_ = anchorNow();
    paused_ = true;
}

void Timeline::unpause() {
    std::lock_guard<std::mutex> lock(m_);
    if (!paused_) return;
    elapsedPausedTime_ += anchorNow() - lastPausedTime_;
    paused_ = false;
}

bool Timeline::isPaused() {
    std::lock_guard<std::mutex> lock(m_);
    return paused_;
}

void Timeline::changeTic(int64_t tic) {
    requirePositiveTic(tic);
    std::lock_guard<std::mutex> lock(m_);
    if (tic == tic_) return;

    // Rebase: fold the time reached so far into offset_, then restart the
    // measurement from "now" at the new tic. The sub-tic remainder is carried
    // forward in anchor units so no time is lost or gained.
    const int64_t now = currentAnchorTime();
    const int64_t elapsed = now - startTime_ - elapsedPausedTime_;
    offset_ += elapsed / tic_;
    startTime_ = now - elapsed % tic_;
    elapsedPausedTime_ = 0;
    if (paused_) lastPausedTime_ = now;  // pause continues from the same point
    tic_ = tic;
}

int64_t Timeline::tic() {
    std::lock_guard<std::mutex> lock(m_);
    return tic_;
}

} // namespace engine::time
