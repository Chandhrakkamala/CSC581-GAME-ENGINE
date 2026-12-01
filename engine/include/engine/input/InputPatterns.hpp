#pragma once
// Milestone 5, Section 2: input chords and sequences (HID lecture, slide 13).
//
// Four layers, each unaware of the ones above it:
//
//   engine::Input            device edges, in arrival order, with timestamps
//   InputPatternSystem       taps, chords and sequences -> action names
//   InputEventSystem         action names -> event::InputEvent (trigger())
//   EventManager / game      queues, records, replays, networks, handles
//
// The designer gives each pattern its keys (a vector, so any N), a timing
// window and an action name:
//
//   patterns.bindTap(SDL_SCANCODE_SPACE, "fire");
//   patterns.bindChord({{SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_D}, "super_dash", 150'000});
//   patterns.bindSequence({{SDL_SCANCODE_D, SDL_SCANCODE_D}, "dash_right", 250'000});
//
// Chords match, in any order, on the press that completes them, when all keys
// are held and the first and last presses are at most `windowUs` apart.
// Overlapping chords: the longer one wins in every press order. If a chord
// completes while a longer chord containing it could still complete (W+D done,
// A of W+A+D not pressed yet), the shorter chord waits until the longer one's
// window has run out (measured from the first press) or one of its keys is
// released; if the longer chord completes first, only it fires. So W+D costs
// up to the longer chord's window in delay, but only when such a longer chord
// is bound. Keys used by a chord are consumed until released, so one physical
// chord fires once.
//
// Sequences match when the newest presses equal the keys in order, with no
// gap between steps longer than `maxGapUs` and (optionally) the whole pattern
// inside `maxTotalUs`. Any other key pressed in between breaks the sequence.
// Sequences are tried longest first, so A, D, D wins over D, D (both complete
// on the last D). Known limit: a sequence that is the START of a longer one
// (D, D inside D, D, A) fires as soon as it completes and the longer one can
// then not complete; avoid binding such pairs, or give them different keys.
//
// Conflicts with the keys' own actions. People never press a chord's keys at
// the same instant, so the first key's own action would fire before the
// chord completes. Each chord chooses:
//   ChordPolicy::Defer    the keys' taps wait for the window and are cancelled
//                         if the chord completes; otherwise they fire late (at
//                         the window's end, or at release if that is sooner).
//                         For one-shot actions (fire, hop).
//   ChordPolicy::Overlay  taps fire at once and the chord fires as well. For
//                         keys that also drive held movement, which a delay
//                         would make feel laggy.
//
// Time is game time (the engine passes Engine::gameTimeline() microseconds),
// so windows freeze while paused. SDL timestamps order presses inside a frame
// and are converted to game time using the time scale. Key repeat is ignored.
//
// Threading: Input is main-thread state, so call update() on the main thread
// (the update callback, or FrameScheduler task 0).

#include "engine/Input.hpp"

#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace engine::event {
class EventManager;
class InputEventSystem;
}

namespace engine::input {

enum class ChordPolicy { Defer, Overlay };

struct ChordBinding {
    std::vector<SDL_Scancode> keys;    // 2 or more distinct keys, any order
    std::string action;
    std::int64_t windowUs = 150'000;   // first press to last press
    ChordPolicy policy = ChordPolicy::Defer;
};

struct SequenceBinding {
    std::vector<SDL_Scancode> keys;    // 2 or more presses, in order; repeats allowed (D, D)
    std::string action;
    std::int64_t maxGapUs = 250'000;   // longest pause between two steps
    std::int64_t maxTotalUs = 0;       // whole pattern; 0 = no limit
};

struct PatternMatch {
    enum class Kind { Tap, Chord, Sequence };
    Kind kind = Kind::Tap;
    std::string action;
    std::int64_t timeUs = 0;           // when the match was decided
};

class InputPatternSystem {
public:
    // A single key's own action, fired on press (or late, see ChordPolicy).
    void bindTap(SDL_Scancode key, std::string action);
    void bindChord(ChordBinding chord);
    void bindSequence(SequenceBinding sequence);
    void clearBindings();

    // ---- core: key edges in time order (no SDL state involved) --------------
    void keyDown(SDL_Scancode key, std::int64_t timeUs);
    void keyUp(SDL_Scancode key, std::int64_t timeUs);
    // Fires deferred taps whose chord window has run out.
    void advance(std::int64_t nowUs);
    // Matches decided since the last call, in the order they were decided.
    std::vector<PatternMatch> takeMatches();

    // Feeds one frame of Input::edges(), converting SDL timestamps to game
    // time: an edge `d` ns before the frame happened d/1000 * timeScale game
    // microseconds before `nowUs` (clamped to this frame). Then advances.
    void processEdges(const std::vector<Input::KeyEdge>& edges, std::uint64_t frameTimestampNs,
                      std::int64_t nowUs, double timeScale = 1.0);

    // ---- glue for the game loop -------------------------------------------------
    // processEdges(Input::edges(), Input::frameTimestampNs(), ...) and then one
    // inputs.trigger(action) per match. Call once per frame after
    // Input::update(). Returns the number of events raised.
    std::size_t update(event::InputEventSystem& inputs, event::EventManager& events,
                       std::int64_t nowUs, double timeScale = 1.0);

    // Forget held keys, pending taps and history (after a replay, a pause
    // menu or a focus loss); bindings are kept.
    void reset();

    std::size_t pendingTaps() const noexcept { return pending_.size(); }
    std::size_t pendingChords() const noexcept { return pendingChords_.size(); }

private:
    struct Held { std::int64_t pressedAt = 0; bool consumed = false; };
    struct Pending { SDL_Scancode key; std::int64_t releaseAt; };
    struct Press { SDL_Scancode key; std::int64_t timeUs; };
    struct PendingChord { std::vector<SDL_Scancode> keys; std::string action; std::int64_t deadline; };

    void emit(PatternMatch::Kind kind, const std::string& action, std::int64_t timeUs);
    void emitTap(SDL_Scancode key, std::int64_t timeUs);
    const ChordBinding* completeChord(SDL_Scancode key);
    // Latest time a longer chord containing `chord` could still complete, or
    // INT64_MIN if none can.
    std::int64_t longerChordDeadline(const ChordBinding& chord, std::int64_t nowUs) const;
    void fireChord(const std::vector<SDL_Scancode>& keys, const std::string& action, std::int64_t timeUs);
    void cancelTaps(const std::vector<SDL_Scancode>& keys);
    void matchSequences(std::int64_t timeUs);
    std::int64_t deferWindow(SDL_Scancode key) const;   // 0 when taps fire at once

    std::map<SDL_Scancode, std::string> taps_;
    std::vector<ChordBinding> chords_;          // longest first
    std::vector<SequenceBinding> sequences_;     // longest first
    std::size_t historyLimit_ = 2;               // longest sequence

    std::map<SDL_Scancode, Held> held_;
    std::vector<Pending> pending_;               // deferred taps, oldest first
    std::vector<PendingChord> pendingChords_;    // chords waiting for a longer chord
    std::deque<Press> history_;
    std::vector<PatternMatch> matches_;
    std::int64_t lastTimeUs_ = std::numeric_limits<std::int64_t>::min();
};

} // namespace engine::input
