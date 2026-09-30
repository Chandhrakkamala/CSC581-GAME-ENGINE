#pragma once
// Section 5, option 2 (extra credit). Remove this file, WorldClock.cpp, and
// the ENGINE_DECENTRALIZED_P2P blocks in PeerSession.cpp to drop option 2.
#include "engine/time/Timeline.hpp"

#include <climits>
#include <cstdint>
#include <mutex>

namespace engine::net {

// Shared world time for peers with no central authority.
//
//   worldTimeUs = local real time (us) + skew + offset
//
// The first peer in the world defines time zero. Later peers estimate their
// offset from a reference peer by exchanging timestamps (Cristian's
// algorithm: assume the reply took half the round trip), keeping the sample
// with the shortest round trip since it had the least room for delay.
// Corrections are applied gradually (at most 10% of elapsed time), so world
// time never jumps or runs backward and platforms never teleport; only very
// large errors (> 100 ms) snap immediately.
//
// World time follows REAL time, not a peer's game timeline: a peer pausing or
// changing its own speed never moves the shared platforms.
class WorldClock {
public:
    explicit WorldClock(int64_t skewUs = 0);

    int64_t nowUs();

    // First peer: world time starts at zero now.
    void startNewWorld();
    // Adopt an offset estimated from a reference peer.
    void correctTo(int64_t offsetUs);

    // Local real time plus skew, in microseconds (used for sync sampling).
    int64_t localUs();

    bool isInitialized();
    int64_t offsetUs();

private:
    std::mutex m_;
    time::Timeline real_;
    int64_t skewUs_;
    int64_t currentOffsetUs_ = 0;
    int64_t targetOffsetUs_ = 0;
    int64_t lastLocalUs_ = 0;
    int64_t lastResultUs_ = INT64_MIN;
    bool initialized_ = false;
};

} // namespace engine::net
