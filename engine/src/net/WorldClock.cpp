#include "engine/net/WorldClock.hpp"

#include <algorithm>
#include <cstdlib>

namespace engine::net {

namespace {
constexpr int64_t kSnapThresholdUs = 100'000;
constexpr int64_t kSlewDivisor = 10;  // correct at most 10% of elapsed time
}

WorldClock::WorldClock(int64_t skewUs) : real_(time::systemClock()), skewUs_(skewUs) {}

int64_t WorldClock::localUs() {
    return real_.getTime() / 1000 + skewUs_;
}

void WorldClock::startNewWorld() {
    std::lock_guard<std::mutex> lock(m_);
    const int64_t local = real_.getTime() / 1000 + skewUs_;
    currentOffsetUs_ = targetOffsetUs_ = -local;
    lastLocalUs_ = local;
    initialized_ = true;
}

void WorldClock::correctTo(int64_t offsetUs) {
    std::lock_guard<std::mutex> lock(m_);
    targetOffsetUs_ = offsetUs;
    if (!initialized_ || std::llabs(offsetUs - currentOffsetUs_) > kSnapThresholdUs) {
        currentOffsetUs_ = offsetUs;
        lastResultUs_ = INT64_MIN;  // a snap may legitimately move time backward
    }
    if (!initialized_) lastLocalUs_ = real_.getTime() / 1000 + skewUs_;
    initialized_ = true;
}

int64_t WorldClock::nowUs() {
    std::lock_guard<std::mutex> lock(m_);
    const int64_t local = real_.getTime() / 1000 + skewUs_;
    const int64_t elapsed = std::max<int64_t>(0, local - lastLocalUs_);
    lastLocalUs_ = local;

    // Slew toward the target offset.
    const int64_t maxStep = elapsed / kSlewDivisor;
    const int64_t diff = targetOffsetUs_ - currentOffsetUs_;
    currentOffsetUs_ += std::clamp(diff, -maxStep, maxStep);

    const int64_t result = std::max(local + currentOffsetUs_, lastResultUs_);
    lastResultUs_ = result;
    return result;
}

bool WorldClock::isInitialized() {
    std::lock_guard<std::mutex> lock(m_);
    return initialized_;
}

int64_t WorldClock::offsetUs() {
    std::lock_guard<std::mutex> lock(m_);
    return currentOffsetUs_;
}

} // namespace engine::net
