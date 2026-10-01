// Tests for Project 2 engine features. Time is driven by ManualClock, so every
// timeline check is exact and no test sleeps.
#include "engine/thread/FrameScheduler.hpp"
#include "engine/thread/Guarded.hpp"
#include "engine/time/Clock.hpp"
#include "engine/time/FrameTiming.hpp"
#include "engine/time/Timeline.hpp"

#ifdef ENGINE_TESTS_WITH_NETWORKING
#include "engine/net/Message.hpp"
#include "engine/net/Protocol.hpp"
#endif

#include <atomic>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using engine::time::ManualClock;
using engine::time::Timeline;

constexpr int64_t kMs = 1'000'000;   // nanoseconds per millisecond
constexpr int64_t kSec = 1'000'000'000;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void expectEq(int64_t actual, int64_t expected, const std::string& message) {
    if (actual != expected) {
        throw std::runtime_error(message + ": expected " + std::to_string(expected) + ", got " +
                                 std::to_string(actual));
    }
}

// ---------------------------------------------------------------- clock

void conversionIsExactForSmallCounts() {
    expectEq(engine::time::countsToNanoseconds(10'000'000, 10'000'000), kSec, "1 s at 10 MHz");
    expectEq(engine::time::countsToNanoseconds(1, 10'000'000), 100, "one 10 MHz count is 100 ns");
}

void conversionDoesNotOverflowAfterLongUptime() {
    // 30 days of uptime on a 10 MHz counter: counts * 1e9 would overflow int64.
    const int64_t frequency = 10'000'000;
    const int64_t counts = 30LL * 24 * 3600 * frequency;
    expectEq(engine::time::countsToNanoseconds(counts, frequency), 30LL * 24 * 3600 * kSec,
             "30 days must convert exactly");
}

void systemClockIsMonotonic() {
    const engine::time::Clock& clock = engine::time::systemClock();
    int64_t last = clock.nowNanoseconds();
    for (int i = 0; i < 1000; ++i) {
        const int64_t now = clock.nowNanoseconds();
        expect(now >= last, "system clock must never go backward");
        last = now;
    }
}

// ---------------------------------------------------------------- timeline

void rootTimelineFollowsClock() {
    ManualClock clock(5 * kSec);
    Timeline real(clock);
    expectEq(real.getTime(), 0, "starts at zero");
    clock.advance(250 * kMs);
    expectEq(real.getTime(), 250 * kMs, "follows the clock");
}

void gameTimeIsMicrosecondsAtNormalSpeed() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, engine::time::kGameTicAtNormalSpeed);
    clock.advance(2 * kSec);
    expectEq(game.getTime(), 2'000'000, "2 s real = 2,000,000 game us at 1x");
}

void pauseFreezesAndUnpauseResumesWithoutJump() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, 1000);

    clock.advance(1 * kSec);
    game.pause();
    expect(game.isPaused(), "must report paused");
    clock.advance(5 * kSec);
    expectEq(game.getTime(), 1'000'000, "time frozen while paused");

    game.unpause();
    expectEq(game.getTime(), 1'000'000, "unpause continues from the paused value");
    clock.advance(1 * kSec);
    expectEq(game.getTime(), 2'000'000, "then advances normally");
}

void repeatedPausesAccumulate() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, 1000);
    for (int i = 0; i < 3; ++i) {
        clock.advance(1 * kSec);
        game.pause();
        clock.advance(10 * kSec);
        game.unpause();
    }
    expectEq(game.getTime(), 3'000'000, "only unpaused time counts");
}

void scalingChangesRateWithoutJump() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, engine::time::ticForScale(1.0));

    clock.advance(1 * kSec);
    expectEq(game.getTime(), 1'000'000, "1x");

    game.changeTic(engine::time::ticForScale(2.0));
    expectEq(game.getTime(), 1'000'000, "no jump when speeding up");
    clock.advance(1 * kSec);
    expectEq(game.getTime(), 3'000'000, "2x: 1 real second adds 2 game seconds");

    game.changeTic(engine::time::ticForScale(0.5));
    expectEq(game.getTime(), 3'000'000, "no jump when slowing down");
    clock.advance(1 * kSec);
    expectEq(game.getTime(), 3'500'000, "0.5x: 1 real second adds half a game second");
}

void scalingMidTicDoesNotJump() {
    ManualClock clock;
    Timeline timeline(clock, 2000);
    clock.advance(1500);
    expectEq(timeline.getTime(), 0, "time is still before the first tic");
    timeline.changeTic(500);
    expectEq(timeline.getTime(), 0, "speeding up mid-tic must not jump forward");
    clock.advance(500);
    expectEq(timeline.getTime(), 1, "new tic advances after 500 anchor units");
}

void scalingWhilePausedKeepsPause() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, 1000);
    clock.advance(1 * kSec);
    game.pause();
    game.changeTic(500);
    clock.advance(1 * kSec);
    expectEq(game.getTime(), 1'000'000, "still frozen after a tic change");
    game.unpause();
    clock.advance(1 * kSec);
    expectEq(game.getTime(), 3'000'000, "resumes at the new rate");
}

void pausingParentFreezesAnchoredChildren() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, 1000);          // microseconds
    Timeline platform(game, 1000);      // milliseconds of game time

    clock.advance(2 * kSec);
    expectEq(platform.getTime(), 2000, "local timeline follows game time");
    game.pause();
    clock.advance(3 * kSec);
    expectEq(platform.getTime(), 2000, "local timeline frozen with its parent");
    game.unpause();
    game.changeTic(500);
    clock.advance(1 * kSec);
    expectEq(platform.getTime(), 4000, "and speeds up with its parent");
}

void invalidTicIsRejected() {
    ManualClock clock;
    Timeline real(clock);
    bool threw = false;
    try {
        Timeline bad(real, 0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "tic 0 must throw");
}

void timelineIsThreadSafe() {
    ManualClock clock;
    Timeline real(clock);
    Timeline game(real, 1000);
    std::atomic<bool> stop{false};
    std::atomic<bool> wentBackward{false};

    std::thread reader([&] {
        int64_t last = game.getTime();
        while (!stop) {
            const int64_t now = game.getTime();
            if (now < last) wentBackward = true;
            last = now;
        }
    });
    for (int i = 0; i < 20'000; ++i) {
        clock.advance(1 * kMs);
        if (i % 7 == 0) game.pause();
        if (i % 7 == 3) game.unpause();
        if (i % 11 == 0) game.changeTic(i % 2 ? 500 : 2000);
    }
    stop = true;
    reader.join();
    expect(!wentBackward, "game time must never run backward under concurrent use");
}

// ---------------------------------------------------------------- frame timing

void scaleConversions() {
    expectEq(engine::time::ticForScale(0.5), 2000, "0.5x");
    expectEq(engine::time::ticForScale(1.0), 1000, "1x");
    expectEq(engine::time::ticForScale(2.0), 500, "2x");
    bool threw = false;
    try {
        engine::time::ticForScale(0.0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "scale 0 must throw");
}

void movingAverageDampensSpikes() {
    engine::time::DeltaSmoother smoother(4);
    smoother.push(16);
    smoother.push(16);
    smoother.push(16);
    expectEq(smoother.push(100), 37, "a single spike is averaged over the window");
    engine::time::DeltaSmoother none(1);
    expectEq(none.push(100), 100, "window 1 means no smoothing");
}

// ---------------------------------------------------------------- threading

void schedulerRunsTasksInParallelEachFrame() {
    engine::thread::FrameScheduler scheduler;
    std::atomic<int> a{0}, b{0}, c{0};
    std::thread::id mainId = std::this_thread::get_id();
    std::atomic<bool> task0OnMain{false};
    std::atomic<bool> workerOffMain{true};

    scheduler.addTask([&](float) {
        task0OnMain = std::this_thread::get_id() == mainId;
        ++a;
    });
    scheduler.addTask([&](float) {
        if (std::this_thread::get_id() == mainId) workerOffMain = false;
        ++b;
    });
    scheduler.addTask([&](float) { ++c; });
    scheduler.start();
    expectEq(static_cast<int64_t>(scheduler.workerCount()), 2, "one worker per extra task");

    for (int frame = 0; frame < 500; ++frame) {
        scheduler.runFrame(0.016f);
        // After runFrame returns, every task has finished this frame (join).
        expect(a == frame + 1 && b == frame + 1 && c == frame + 1, "all tasks finish before runFrame returns");
    }
    scheduler.stop();
    expect(task0OnMain, "task 0 runs on the calling thread");
    expect(workerOffMain, "other tasks run on worker threads");
}

void schedulerPassesDtAndRethrows() {
    engine::thread::FrameScheduler scheduler;
    std::atomic<float> seen{0.0f};
    scheduler.addTask([](float) {});
    scheduler.addTask([&](float dt) {
        seen = dt;
        if (dt > 1.0f) throw std::runtime_error("boom");
    });
    scheduler.start();
    scheduler.runFrame(0.5f);
    expect(seen == 0.5f, "workers receive the frame's dt");
    bool threw = false;
    try {
        scheduler.runFrame(2.0f);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    expect(threw, "a worker's exception reaches the caller");
    scheduler.runFrame(0.1f);  // still usable afterwards
    scheduler.stop();
}

void guardedValueIsConsistent() {
    engine::thread::Guarded<std::vector<int>> shared;
    std::thread writer([&] {
        for (int i = 0; i < 10'000; ++i) shared.with([&](std::vector<int>& v) { v.push_back(i); });
    });
    for (int i = 0; i < 1000; ++i) {
        const std::vector<int> copy = shared.get();
        for (std::size_t j = 0; j < copy.size(); ++j) {
            expect(copy[j] == static_cast<int>(j), "a copy is never taken mid-update");
        }
    }
    writer.join();
    expectEq(static_cast<int64_t>(shared.get().size()), 10'000, "all writes kept");
}

#ifdef ENGINE_TESTS_WITH_NETWORKING
// ---------------------------------------------------------------- messages

void messageRoundTrip() {
    using namespace engine::net;
    Message message;
    message.type = "WORLD";
    message.fields = {"123456", "7", "cs"};
    EntityState player;
    player.id = 3;
    player.kind = EntityKind::Player;
    player.x = 120.5f;
    player.y = -4.25f;
    player.width = 40.0f;
    player.height = 56.0f;
    player.velocityX = 300.0f;
    player.velocityY = -720.125f;
    player.rgba = 0x4AE1FFFF;
    player.extra = "facing=1,0 hop=12";
    message.entities.push_back(player);
    message.peers.push_back(PeerInfo{2, "localhost", 5702, 5802});

    const auto decoded = decode(encode(message));
    expect(decoded.has_value(), "decodes");
    expect(decoded->type == "WORLD" && decoded->fieldInt(0) == 123456, "header survives");
    expect(decoded->entities.size() == 1 && decoded->peers.size() == 1, "counts survive");
    const EntityState& e = decoded->entities.front();
    expect(e.id == 3 && e.kind == EntityKind::Player, "id and kind");
    expect(e.x == 120.5f && e.y == -4.25f && e.velocityY == -720.125f, "floats are exact");
    expect(e.rgba == 0x4AE1FFFF, "color");
    expect(e.extra == "facing=1,0 hop=12", "extra with spaces");
    expect(decoded->peers.front().peerPort == 5702, "peer port");
}

void malformedMessagesAreRejected() {
    using namespace engine::net;
    expect(!decode("").has_value(), "empty");
    expect(!decode("WORLD 1 2\nE 1 0 not-a-number 0 0 0 0 0 ff").has_value(), "bad float");
    expect(!decode("WORLD 1 2\nE 1 9 0 0 0 0 0 0 ff").has_value(), "bad kind");
    expect(!decode("WORLD 1 2\ngarbage").has_value(), "unknown line");
}

void platformPathIsDeterministicAndBounces() {
    using namespace engine::net;
    PlatformPath path;
    path.startX = 200.0f;
    path.endX = 600.0f;
    path.periodUs = 8'000'000;  // 4 s out, 4 s back, 100 px/s

    expect(path.stateAt(0).x == 200.0f, "t=0 at start");
    expect(path.stateAt(3'000'000).x == 500.0f, "t=3 s: 500 moving right");
    expect(path.stateAt(3'000'000).velocityX == 100.0f, "moving right at 100 px/s");
    expect(path.stateAt(5'000'000).x == 500.0f, "t=5 s: 500 moving left");
    expect(path.stateAt(5'000'000).velocityX == -100.0f, "moving left");
    expect(path.stateAt(10'000'000).x == 400.0f, "t=10 s wraps into the next cycle");
    expect(path.stateAt(-2'000'000).x == 400.0f, "negative time is handled");
}
#endif

} // namespace

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests{
        {"clock: exact conversion", conversionIsExactForSmallCounts},
        {"clock: no overflow after long uptime", conversionDoesNotOverflowAfterLongUptime},
        {"clock: monotonic", systemClockIsMonotonic},
        {"timeline: root follows clock", rootTimelineFollowsClock},
        {"timeline: game time in microseconds", gameTimeIsMicrosecondsAtNormalSpeed},
        {"timeline: pause/unpause without jump", pauseFreezesAndUnpauseResumesWithoutJump},
        {"timeline: repeated pauses", repeatedPausesAccumulate},
        {"timeline: 0.5x/1x/2x without jump", scalingChangesRateWithoutJump},
        {"timeline: mid-tic speed change", scalingMidTicDoesNotJump},
        {"timeline: scale while paused", scalingWhilePausedKeepsPause},
        {"timeline: anchored children", pausingParentFreezesAnchoredChildren},
        {"timeline: invalid tic", invalidTicIsRejected},
        {"timeline: thread safety", timelineIsThreadSafe},
        {"frame timing: scale conversions", scaleConversions},
        {"frame timing: moving average", movingAverageDampensSpikes},
        {"threads: fork-join scheduler", schedulerRunsTasksInParallelEachFrame},
        {"threads: dt and exceptions", schedulerPassesDtAndRethrows},
        {"threads: guarded value", guardedValueIsConsistent},
#ifdef ENGINE_TESTS_WITH_NETWORKING
        {"net: message round trip", messageRoundTrip},
        {"net: malformed messages", malformedMessagesAreRejected},
        {"net: deterministic platform path", platformPathIsDeterministicAndBounces},
#endif
    };

    int failures = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
            std::cout << "[PASS] " << name << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cout << "[FAIL] " << name << ": " << error.what() << '\n';
        }
    }
    std::cout << (tests.size() - failures) << "/" << tests.size() << " passed\n";
    return failures == 0 ? 0 : 1;
}
