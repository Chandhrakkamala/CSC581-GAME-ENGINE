#pragma once
#include "engine/time/Clock.hpp"

#include <cstdint>
#include <mutex>

namespace engine::time {

// A uni-directional time axis measured in whole tics (Lecture 06).
//
// A timeline is either:
//   - a root timeline, reading a Clock directly (units: nanoseconds / tic), or
//   - an anchored timeline, reading another Timeline (units: anchor units / tic).
//
// Engine hierarchy:
//   real time   (root, SystemClock, tic 1        -> nanoseconds)
//   game time   (anchored to real,  tic 1000     -> microseconds at 1.0x)
//   local time  (anchored to game, e.g. one per platform or animation)
//
// Pausing a timeline freezes it and every timeline anchored to it.
// A bigger tic means slower time: game time at tic 2000 runs at 0.5x.
//
// Thread safety: every public function locks this timeline's mutex. An
// anchored timeline then calls its anchor, which locks the anchor's mutex.
// Locks are always taken child -> parent, never the reverse, so no deadlock.
class Timeline {
public:
    explicit Timeline(const Clock& clock, int64_t tic = 1);
    Timeline(Timeline& anchor, int64_t tic);

    Timeline(const Timeline&) = delete;
    Timeline& operator=(const Timeline&) = delete;

    // (anchorNow - startTime - elapsedPausedTime) / tic, plus time carried
    // over from before the last tic change. Frozen while paused.
    int64_t getTime();

    void pause();
    void unpause();
    bool isPaused();

    // Changes the tic without making time jump: the time reached so far is
    // kept, and only time from now on advances at the new rate.
    void changeTic(int64_t tic);
    int64_t tic();

private:
    int64_t anchorNow() const;          // caller must hold m_
    int64_t currentAnchorTime() const;  // anchorNow(), or pause point if paused

    mutable std::mutex m_;
    const Clock* clock_ = nullptr;   // set for root timelines
    Timeline* anchor_ = nullptr;     // set for anchored timelines
    int64_t startTime_ = 0;          // anchor time at creation (or last rebase)
    int64_t elapsedPausedTime_ = 0;  // anchor units spent paused since startTime_
    int64_t lastPausedTime_ = 0;     // anchor time when pause() was called
    int64_t tic_ = 1;                // anchor units per unit of this timeline
    int64_t offset_ = 0;             // own units carried over across tic changes
    bool paused_ = false;
};

} // namespace engine::time
