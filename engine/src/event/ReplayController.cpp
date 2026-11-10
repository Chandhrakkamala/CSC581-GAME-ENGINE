#include "engine/event/ReplayController.hpp"

#include "engine/event/CoreEvents.hpp"

#include <algorithm>

namespace engine::event {

ReplayController::ReplayController(EventManager& events, const EventTypeRegistry& registry)
    : events_(events), registry_(registry) {
    subscriptions_.push_back(events_.subscribe<StartRecordingEvent>([this](const StartRecordingEvent&) { startRecording(); }));
    subscriptions_.push_back(events_.subscribe<StopRecordingEvent>([this](const StopRecordingEvent&) { stopRecording(); }));
    subscriptions_.push_back(events_.subscribe<StartPlaybackEvent>([this](const StartPlaybackEvent&) { startPlayback(); }));
    subscriptions_.push_back(events_.subscribe<StopPlaybackEvent>([this](const StopPlaybackEvent&) { stopPlayback(); }));
    subscriptions_.push_back(events_.subscribe<PlaybackControlEvent>([this](const PlaybackControlEvent& e) {
        speed_ = std::clamp(e.speed, 0.1, 8.0);
        paused_ = e.paused;
    }));
    observer_ = events_.addObserver([this](const std::any& p, const EventInfo& i) { onDispatched(p, i); });
    events_.setAdmitFilter([this](const std::type_index& t, Origin o) { return admit(t, o); });
}

ReplayController::~ReplayController() {
    events_.setAdmitFilter({});
    events_.removeObserver(observer_);
    for (const auto id : subscriptions_) events_.unsubscribe(id);
}

void ReplayController::addStateProvider(const std::string& name, StateProvider& provider) {
    providers_.emplace_back(name, &provider);
}

Snapshot ReplayController::capture() {
    Snapshot snapshot;
    for (auto& [name, provider] : providers_) snapshot[name] = provider->capture();
    return snapshot;
}

void ReplayController::restore(const Snapshot& snapshot) {
    for (auto& [name, provider] : providers_) {
        const auto it = snapshot.find(name);
        if (it != snapshot.end()) provider->restore(it->second);
    }
}

// ---- admit filter: silences live causes while a replay plays -------------------

bool ReplayController::admit(const std::type_index& type, Origin origin) const {
    if (mode_ != Mode::Playing || origin == Origin::Replay) return true;
    const auto* info = registry_.find(type);
    if (!info) return true;                                   // game-private events are untouched
    if (info->role == Role::Control) return true;             // the user must still be able to stop
    if (info->role == Role::Cause) return false;              // live input: the recording supplies it
    return origin != Origin::Remote;                          // network data: the recording supplies it
}

// ---- recording -------------------------------------------------------------------

void ReplayController::startRecording() {
    if (mode_ != Mode::Idle) return;
    recording_ = Recording{};
    recording_.startTime = events_.timeline().getTime();
    recording_.initial = capture();
    frameCounter_ = 0;
    unrecorded_ = 0;
    mode_ = Mode::Recording;
}

void ReplayController::stopRecording() {
    if (mode_ == Mode::Recording) mode_ = Mode::Idle;
}

void ReplayController::onDispatched(const std::any& payload, const EventInfo& info) {
    const auto* type = registry_.find(std::type_index(payload.type()));

    if (mode_ == Mode::Playing) {
        // Collect regenerated effects so stopPlayback can compare them.
        if (type && type->role == Role::Effect && info.origin == Origin::Local) {
            RecordedEvent e;
            e.frame = playIndex_ ? playIndex_ - 1 : 0;
            e.name = type->name;
            e.fields = type->serialize(payload);
            actualEffects_.push_back(std::move(e));
        }
        return;
    }
    if (mode_ != Mode::Recording || info.origin == Origin::Replay) return;
    if (!type) { ++unrecorded_; return; }
    if (type->role == Role::Control) return;

    RecordedEvent e;
    e.frame = frameCounter_ ? frameCounter_ - 1 : 0;
    e.relTimeUs = info.due - recording_.startTime;
    e.name = type->name;
    e.fields = type->serialize(payload);
    e.source = info.source;
    e.cause = type->role == Role::Cause || info.origin == Origin::Remote;
    recording_.events.push_back(std::move(e));
}

// ---- playback --------------------------------------------------------------------

void ReplayController::startPlayback() {
    if (mode_ != Mode::Idle || !recording_.valid()) return;
    preState_ = restoreAfter_ ? capture() : Snapshot{};
    // Live events queued before this moment must not reach the replayed world.
    events_.discardIf([this](const std::type_index& type, const EventInfo&) {
        const auto* info = registry_.find(type);
        return info && info->role != Role::Control;
    });
    restore(recording_.initial);
    playIndex_ = eventIndex_ = keyframeIndex_ = 0;
    credit_ = 0;
    actualEffects_.clear();
    report_ = ReplayReport{};
    report_.ran = true;
    mode_ = Mode::Playing;
    if (listener_) listener_(true);
}

void ReplayController::stopPlayback() {
    if (mode_ == Mode::Playing) finishPlayback(false);
}

void ReplayController::finishPlayback(bool completed) {
    report_.completed = completed;
    report_.framesPlayed = playIndex_;

    // Verify: the same effects, in the same order, for the frames that played.
    std::vector<const RecordedEvent*> expected;
    for (const auto& e : recording_.events) {
        if (!e.cause && e.frame < std::max<std::size_t>(playIndex_, 1)) expected.push_back(&e);
    }
    report_.expectedEffects = expected.size();
    report_.actualEffects = actualEffects_.size();
    report_.effectsMatch = true;
    const auto n = std::min(expected.size(), actualEffects_.size());
    for (std::size_t i = 0; i < n && report_.effectsMatch; ++i) {
        const auto& want = *expected[i];
        const auto& got = actualEffects_[i];
        if (want.name != got.name || want.fields != got.fields || want.frame != got.frame) {
            report_.effectsMatch = false;
            report_.firstMismatch = "effect #" + std::to_string(i) + ": expected " + want.name + " at frame " +
                                    std::to_string(want.frame) + ", got " + got.name + " at frame " +
                                    std::to_string(got.frame);
        }
    }
    if (report_.effectsMatch && expected.size() != actualEffects_.size()) {
        report_.effectsMatch = false;
        report_.firstMismatch = "expected " + std::to_string(expected.size()) + " effects, got " +
                                std::to_string(actualEffects_.size());
    }

    mode_ = Mode::Idle;
    if (restoreAfter_) restore(preState_);
    if (listener_) listener_(false);
}

// Drops frames older than the rolling window. The latest keyframe at or before
// the window's start becomes the initial snapshot; frame numbers shift down.
void ReplayController::trimToWindow() {
    if (window_ == 0 || recording_.frames.size() <= window_ + keyframeInterval_) return;
    const std::uint64_t wanted = recording_.frames.size() - window_;
    std::size_t pick = recording_.keyframes.size();
    for (std::size_t i = 0; i < recording_.keyframes.size(); ++i) {
        if (recording_.keyframes[i].frame <= wanted) pick = i;
    }
    if (pick == recording_.keyframes.size()) return;
    const std::uint64_t cut = recording_.keyframes[pick].frame;
    recording_.initial = recording_.keyframes[pick].state;
    recording_.frames.erase(recording_.frames.begin(), recording_.frames.begin() + static_cast<std::ptrdiff_t>(cut));
    recording_.keyframes.erase(recording_.keyframes.begin(), recording_.keyframes.begin() + static_cast<std::ptrdiff_t>(pick) + 1);
    for (auto& key : recording_.keyframes) key.frame -= cut;
    std::vector<RecordedEvent> kept;
    for (auto& e : recording_.events) {
        if (e.frame < cut) continue;
        e.frame -= cut;
        kept.push_back(std::move(e));
    }
    recording_.events = std::move(kept);
    frameCounter_ -= cut;
}

// ---- the per-frame pair ----------------------------------------------------------

void ReplayController::beginFrame(float liveDt, std::int64_t liveTimeUs) {
    liveDt_ = liveDt;
    liveTime_ = liveTimeUs;
    liveReady_ = true;
    if (mode_ == Mode::Playing && !paused_) credit_ += speed_;
}

bool ReplayController::nextFrame(FrameInput& out) {
    if (mode_ != Mode::Playing) {
        if (!liveReady_) return false;
        liveReady_ = false;
        out = FrameInput{liveDt_, liveTime_};
        if (mode_ == Mode::Recording) {
            // A keyframe is taken before the step of every Nth frame.
            if (frameCounter_ > 0 && frameCounter_ % keyframeInterval_ == 0) {
                recording_.keyframes.push_back(Keyframe{frameCounter_, capture()});
            }
            recording_.frames.push_back(RecordedFrame{liveDt_, liveTime_});
            ++frameCounter_;
            trimToWindow();
        }
        return true;
    }

    if (playIndex_ >= recording_.frames.size()) {
        finishPlayback(true);
        return false;
    }
    if (paused_ || credit_ < 1.0) {
        // No frame advances this outer frame (paused, or slow motion). Control
        // events (Resume, Stop, speed changes) still need a dispatch, otherwise
        // a loop that only dispatches after simulating would never see them.
        events_.dispatchDue();
        if (mode_ != Mode::Playing) return nextFrame(out);   // a Stop took effect: carry on live
        return false;
    }
    credit_ -= 1.0;

    // Repair drift: if the live state no longer matches the recorded keyframe,
    // count it and snap back.
    while (keyframeIndex_ < recording_.keyframes.size() && recording_.keyframes[keyframeIndex_].frame < playIndex_) {
        ++keyframeIndex_;
    }
    if (keyframeIndex_ < recording_.keyframes.size() && recording_.keyframes[keyframeIndex_].frame == playIndex_) {
        const auto& key = recording_.keyframes[keyframeIndex_];
        if (capture() != key.state) {
            ++report_.keyframeDrifts;
            restore(key.state);
        }
    }

    // Re-inject this frame's causes, in recorded order, all at one due time and
    // one priority so the recorded order is exactly the delivery order.
    const auto due = events_.timeline().getTime();
    while (eventIndex_ < recording_.events.size() && recording_.events[eventIndex_].frame <= playIndex_) {
        const auto& e = recording_.events[eventIndex_++];
        if (!e.cause) continue;
        if (auto payload = registry_.deserialize(e.name, e.fields)) {
            EventInfo meta;
            meta.origin = Origin::Replay;
            meta.source = e.source;
            meta.timestamp = recording_.startTime + e.relTimeUs;
            events_.enqueueErased(std::move(*payload), due, meta);
        }
    }

    const auto& frame = recording_.frames[playIndex_++];
    out = FrameInput{frame.dt, frame.timeUs};
    return true;
}

} // namespace engine::event
