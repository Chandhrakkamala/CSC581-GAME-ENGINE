#pragma once
// NEW (Milestone 4). Record and replay, built on the event system.
//
// Model: INPUT REPLAY WITH KEYFRAME CORRECTION.
//   Handlers are code and cannot be recorded, but they are deterministic
//   functions of (state, event). So the recording stores what the simulation
//   cannot work out for itself, and playback re-executes the real handlers:
//     * the initial state (snapshot) and a keyframe every N frames,
//     * the dt and world time of every frame,
//     * CAUSES: Role::Cause events (input) and every Remote-origin event,
//     * EFFECTS (collision, death, spawn), only to VERIFY playback: a replay
//       must regenerate the same effects in the same order (ReplayReport).
//   Playback restores the initial snapshot, feeds back the recorded frames and
//   causes (Origin::Replay), and silences live causes through the manager's
//   admit filter so nothing is produced twice. Keyframes repair float drift.
//
// Controlled by events handled by the same EventManager:
//   StartRecordingEvent / StopRecordingEvent / StartPlaybackEvent /
//   StopPlaybackEvent / PlaybackControlEvent (speed, pause).
//
// Game loop contract (one place to adopt, same shape for every game):
//
//     bridge.pump();                         // network events -> manager
//     /* gather input -> InputEventSystem raises InputEvents */
//     replay.beginFrame(liveDt, liveTimeUs);
//     ReplayController::FrameInput f;
//     while (replay.nextFrame(f)) {          // live: once. playing: 0..n times
//         simulate(f.dt, f.timeUs);          // collision etc. raise events
//         events.dispatchDue();              // handlers, then observers
//     }
//
// While playback is paused (or slowed) no frame advances, and nextFrame()
// itself dispatches due events before it returns false, so Resume / Stop /
// speed controls are never stuck waiting for a frame.
//
// Rules for deterministic games: simulate only from (state, dt, timeUs, events);
// no wall-clock reads and no unseeded randomness inside the simulation.
#include "engine/event/EventManager.hpp"
#include "engine/event/EventRegistry.hpp"
#include "engine/event/SceneState.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace engine::event {

using Snapshot = std::map<std::string, std::vector<std::string>>;  // provider name -> lines

struct RecordedFrame { float dt = 0; std::int64_t timeUs = 0; };
struct RecordedEvent {
    std::uint64_t frame = 0;          // frame being simulated when it was dispatched
    std::int64_t relTimeUs = 0;       // Timeline time since recording started
    std::string name;                 // EventTypeRegistry name
    std::vector<std::string> fields;  // EventTypeRegistry payload
    std::uint32_t source = 0;
    bool cause = false;               // replayed; otherwise only verified
};
struct Keyframe { std::uint64_t frame = 0; Snapshot state; };

struct Recording {
    Snapshot initial;
    std::vector<RecordedFrame> frames;
    std::vector<Keyframe> keyframes;
    std::vector<RecordedEvent> events;
    std::int64_t startTime = 0;
    bool valid() const { return !frames.empty(); }
};

struct ReplayReport {
    bool ran = false;
    bool completed = false;           // reached the last frame (not stopped early)
    std::size_t framesPlayed = 0;
    std::size_t expectedEffects = 0, actualEffects = 0;
    bool effectsMatch = false;        // same effects, same order, same frames
    std::size_t keyframeDrifts = 0;   // keyframes where the live state had diverged
    std::string firstMismatch;
};

class ReplayController {
public:
    enum class Mode { Idle, Recording, Playing };
    struct FrameInput { float dt = 0; std::int64_t timeUs = 0; };

    ReplayController(EventManager& events, const EventTypeRegistry& registry);
    ~ReplayController();
    ReplayController(const ReplayController&) = delete;
    ReplayController& operator=(const ReplayController&) = delete;

    // Register before recording. The provider must outlive the controller.
    void addStateProvider(const std::string& name, StateProvider& provider);
    void setKeyframeInterval(std::uint64_t frames) { keyframeInterval_ = frames ? frames : 1; }
    // Keep only the last ~`frames` frames while recording (0 = keep everything).
    // The oldest keyframe inside the window becomes the new initial snapshot,
    // so what remains still replays exactly. A "kill-cam" uses this to show
    // the last seconds of a life, not the whole life.
    void setRollingWindow(std::uint64_t frames) { window_ = frames; }
    // Put the live world back when playback ends (default true).
    void setRestoreAfterPlayback(bool restore) { restoreAfter_ = restore; }
    // Called with true when playback starts and false when it ends. The game
    // uses it to stop applying live network state, and to call
    // NetworkEventBridge::setEnabled(!playing).
    void setPlaybackListener(std::function<void(bool playing)> listener) { listener_ = std::move(listener); }

    Mode mode() const { return mode_; }
    bool isRecording() const { return mode_ == Mode::Recording; }
    bool isPlaying() const { return mode_ == Mode::Playing; }

    void beginFrame(float liveDt, std::int64_t liveTimeUs);
    bool nextFrame(FrameInput& out);

    const Recording& recording() const { return recording_; }
    void setRecording(Recording recording) { recording_ = std::move(recording); }  // e.g. loaded from disk
    const ReplayReport& lastReport() const { return report_; }
    std::size_t unrecordedEvents() const { return unrecorded_; }  // dispatched but not in the registry

    // The same operations the control events perform, for code that is not
    // event driven. Both entry points behave identically.
    void startRecording();
    void stopRecording();
    void startPlayback();
    void stopPlayback();

private:
    Snapshot capture();
    void restore(const Snapshot& snapshot);
    void onDispatched(const std::any& payload, const EventInfo& info);
    bool admit(const std::type_index& type, Origin origin) const;
    void finishPlayback(bool completed);
    void trimToWindow();

    EventManager& events_;
    const EventTypeRegistry& registry_;
    std::vector<std::pair<std::string, StateProvider*>> providers_;
    std::vector<EventManager::SubscriptionId> subscriptions_;
    EventManager::SubscriptionId observer_ = 0;
    std::function<void(bool)> listener_;

    Mode mode_ = Mode::Idle;
    Recording recording_;
    std::uint64_t keyframeInterval_ = 60;
    std::uint64_t window_ = 0;
    bool restoreAfter_ = true;
    std::size_t unrecorded_ = 0;

    // recording / live frame
    float liveDt_ = 0;
    std::int64_t liveTime_ = 0;
    bool liveReady_ = false;
    std::uint64_t frameCounter_ = 0;

    // playback
    std::size_t playIndex_ = 0, eventIndex_ = 0, keyframeIndex_ = 0;
    double speed_ = 1.0, credit_ = 0;
    bool paused_ = false;
    Snapshot preState_;
    ReplayReport report_;
    std::vector<RecordedEvent> actualEffects_;
};

} // namespace engine::event
