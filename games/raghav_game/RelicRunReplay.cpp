#include "RelicRunReplay.hpp"
#include <algorithm>
#include <cmath>

namespace raghav_game {
using namespace engine::event;

namespace {
constexpr std::int64_t kMaxRecordingUs = 60'000'000;
constexpr std::size_t kMaxRecordingBytes = 64 * 1024 * 1024;
constexpr std::size_t kMaxRecordingFrames = 7200;
constexpr std::int64_t kFinalFrameHoldUs = 16'667;
} // namespace

RelicRunReplay::RelicRunReplay(engine::time::Timeline& time) : time_(time), events_(time) {
    events_.subscribe<StartRecordingEvent>([this](const auto&) { startRecording(); });
    events_.subscribe<StopRecordingEvent>([this](const auto&) { stopRecording(); });
    events_.subscribe<StartPlaybackEvent>([this](const auto&) { startPlayback(); });
    events_.subscribe<StopPlaybackEvent>([this](const auto&) { stopPlayback(); });
    events_.subscribe<PlaybackControlEvent>([this](const auto& e) {
        if (!playing() || !std::isfinite(e.speed)) {
            return;
        }
        speed_ = std::clamp(e.speed, 0.1, 8.0);
        mode_ = e.paused ? Mode::Paused : Mode::Playing;
        lastTick_ = time_.getTime();
        status_ = e.paused ? "REPLAY PAUSED - F8 RESUME / F9 RETURN"
                           : "HISTORICAL REPLAY - F8 PAUSE / F9 RETURN";
    });
    events_.subscribe<RestoreFrame>([this](const RestoreFrame& e) { playback_.restore(*e.state); });
}

void RelicRunReplay::startRecording() {
    if (!live_ || playing()) {
        return;
    }
    frames_.clear();
    bytes_ = 0;
    started_ = time_.getTime();
    mode_ = Mode::Recording;
    status_ = "RECORDING - F6 END (60 S / 64 MIB LIMIT)";
    captureFrame(*live_);
}

void RelicRunReplay::stopRecording() {
    if (!recording()) {
        return;
    }
    mode_ = frames_.empty() ? Mode::Empty : Mode::Ready;
    status_ = "RECORDING READY - F7 PLAY / F5 NEW RECORDING";
}

void RelicRunReplay::startPlayback() {
    if (recording() || frames_.empty() || playing()) {
        return;
    }
    mode_ = Mode::Playing;
    elapsed_ = 0;
    next_ = 1;
    speed_ = 1;
    lastTick_ = time_.getTime();
    events_.raise(RestoreFrame{frames_.front().state});
    status_ = "HISTORICAL REPLAY - F8 PAUSE / F9 RETURN";
}

void RelicRunReplay::stopPlayback() {
    if (!playing()) {
        return;
    }
    mode_ = Mode::Ready;
    status_ = "LIVE GAME - F7 REPLAY / F5 NEW RECORDING";
}

void RelicRunReplay::captureFrame(const RelicRunWorld& live) {
    if (!recording()) {
        return;
    }
    const auto now = time_.getTime() - started_;
    auto state = std::make_shared<RunSnapshot>(live.capture());
    const auto size = sizeof(RunSnapshot) + state->objects.size() * sizeof(RunObjectState);
    if (now > kMaxRecordingUs || bytes_ + size > kMaxRecordingBytes ||
        frames_.size() >= kMaxRecordingFrames) {
        stopRecording();
        status_ = "RECORDING LIMIT REACHED - F7 PLAY";
        return;
    }
    if (!frames_.empty() && frames_.back().time == now) {
        bytes_ -=
            sizeof(RunSnapshot) + frames_.back().state->objects.size() * sizeof(RunObjectState);
        frames_.pop_back();
    }
    frames_.push_back(Frame{now, std::move(state)});
    bytes_ += size;
}

void RelicRunReplay::update(const RelicRunWorld& live) {
    live_ = &live;
    events_.dispatchDue(); // controls run even if game time or playback is paused
    live_ = nullptr;
    const auto now = time_.getTime();
    if (mode_ != Mode::Playing) {
        lastTick_ = now;
        return;
    }
    elapsed_ += std::max<std::int64_t>(0, now - lastTick_) * speed_;
    lastTick_ = now;
    // Skip intermediate states when rendering falls behind the playhead.
    std::shared_ptr<const RunSnapshot> due;
    while (next_ < frames_.size() && frames_[next_].time <= elapsed_) {
        due = frames_[next_++].state;
    }
    if (due) {
        events_.raise(RestoreFrame{std::move(due)});
    }
    events_.dispatchDue();
    // Keep the final frame visible for one normal frame before returning live.
    if (next_ == frames_.size() && elapsed_ > frames_.back().time + kFinalFrameHoldUs) {
        stopPlayback();
    }
}
} // namespace raghav_game
