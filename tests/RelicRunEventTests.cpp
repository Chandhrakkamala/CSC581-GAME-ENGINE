#include "RelicRunReplay.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace raghav_game;
using namespace engine::object;
using namespace engine::event;

namespace {
void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}

void near(float actual, float expected, const char* message) {
    require(std::abs(actual - expected) < 0.05f, message);
}

struct Fixture {
    engine::time::ManualClock clock;
    engine::time::Timeline time{clock, 1000};
    RelicRunWorld world{true, &time};

    void advance(std::int64_t us = 10'000) { clock.advance(us * 1000); }
};

void eventDrivenGameplay() {
    Fixture f;
    std::vector<std::string> effects;
    auto& events = f.world.events();
    events.subscribe<RunInput>([&](const auto&) { effects.push_back("input"); });
    events.subscribe<RunCollision>([&](const auto& e) {
        if (e.kind == ContactKind::DeathZone) {
            effects.push_back("collision");
        }
    });
    events.subscribe<RunDeath>([&](const auto&) { effects.push_back("death"); });
    events.subscribe<RunSpawn>([&](const auto&) { effects.push_back("spawn"); });
    f.world.step(.01f, {1, false, false}, 0);
    near(f.world.player().x, 103.2f, "press affects this frame's movement");
    f.world.step(.01f, {}, 0);
    near(f.world.player().x, 103.2f, "release stops this frame's movement");
    auto& scene = f.world.scene();
    scene.get<Transform>(kLocalPlayer) = {3300, 202, 48, 64};
    f.world.step(1.0f / 120, {}, 0);
    require(f.world.progress().hasRelic(), "contact handler collects relic");
    effects.clear();
    scene.get<Transform>(kLocalPlayer) = {2000, 1050, 48, 64};
    require(f.world.step(1.0f / 120, {}, 0), "pit causes reset in the same step");
    require(effects == std::vector<std::string>{"input", "collision", "death", "spawn"},
            "pit follows queued input/collision/death/spawn path");
    near(f.world.player().x, 100, "pit chooses designated spawn");
    near(f.world.player().velocityY, 0, "spawn clears vertical velocity");
    require(!f.world.progress().hasRelic(), "spawn resets progress");
    require(!scene.get<Collectible>(kLevelBase + 400).collected, "spawn restores relic");
    const auto generation = f.world.capture().generation;
    events.raise(RunDeath{0, generation - 1});
    events.dispatchDue();
    require(f.world.capture().generation == generation, "stale death cannot reset a new life");
    f.world.step(0, {0, false, true}, 0);
    require(f.world.capture().generation == generation + 1, "restart is a spawn even while paused");
}

void lethalContactWinsOverReward() {
    Fixture f;
    auto& s = f.world.scene();
    s.get<Transform>(kLocalPlayer) = {680, 916, 48, 64};
    s.get<Transform>(kLevelBase + 300) = {680, 916, 28, 28};
    require(f.world.step(.01f, {}, 0), "hazard is lethal");
    require(f.world.progress().jewelsCollected() == 0, "same-step reward cannot survive death");
}

void bridgeChangesPhysics() {
    Fixture f;
    auto& s = f.world.scene();
    s.get<Transform>(kLocalPlayer) = {2525, 916, 48, 64};
    f.world.step(.01f, {}, 0);
    require(f.world.gateOpen(), "offline switch contact opens bridge through an event");
    s.get<Transform>(kLocalPlayer) = {2100, 880, 48, 64};
    s.get<Body>(kLocalPlayer) = {0, 0, true};
    for (int i = 0; i < 60; ++i) {
        f.world.step(1.0f / 120, {}, 0);
    }
    near(f.world.player().y, 916, "opened bridge supports player over pit");
    require(f.world.support() == kBridge, "bridge participates in landing handler");
    f.world.restart();
    require(f.world.gateOpen(), "personal restart does not undo shared gate");
}

void replayIsHistoricalAndIsolated() {
    Fixture f;
    RelicRunReplay replay(f.time);
    f.world.applyRemote(77, engine::Entity(700, 800, 48, 64), true);
    replay.controls().raise(StartRecordingEvent{});
    replay.update(f.world);
    f.advance();
    f.world.step(.01f, {1, false, false}, 0);
    replay.captureFrame(f.world); // 10 ms: x=103.2
    f.advance();
    f.world.scene().get<Transform>(kLocalPlayer) = {3300, 202, 48, 64};
    f.world.step(1.0f / 120, {}, 0);
    replay.captureFrame(f.world); // 20 ms: relic
    f.advance();
    f.world.scene().get<Transform>(kLocalPlayer) = {2000, 1050, 48, 64};
    f.world.step(1.0f / 120, {}, 0);
    f.world.retainRemotePlayers({});
    replay.captureFrame(f.world); // 30 ms: reset, peer left
    replay.controls().raise(StopRecordingEvent{});
    replay.update(f.world);
    require(replay.frameCount() == 4, "record initial and three state frames");
    f.world.scene().get<Transform>(kLocalPlayer).x = 1200;
    int liveEffects = 0;
    f.world.events().addObserver([&](const auto&, const auto&) { ++liveEffects; });
    f.world.step(0, {}, 0);
    require(liveEffects > 0, "live effect observer detects real dispatch");
    liveEffects = 0;
    replay.controls().raise(StartPlaybackEvent{});
    replay.update(f.world);
    near(replay.playback().player().x, 100, "playback begins at recorded position");
    require(replay.playback().scene().view<RemotePlayer>().size() == 1,
            "historical peer membership restored");
    f.advance();
    replay.update(f.world);
    near(replay.playback().player().x, 103.2f, "playback shows recorded movement");
    replay.controls().raise(PlaybackControlEvent{1, true});
    replay.update(f.world);
    f.advance(1'000'000);
    replay.update(f.world);
    near(replay.playback().player().x, 103.2f, "paused replay stays put while real time passes");
    replay.controls().raise(PlaybackControlEvent{1, false});
    replay.update(f.world);
    f.advance();
    replay.update(f.world);
    require(replay.playback().progress().hasRelic(), "recorded relic state appears");
    f.advance();
    replay.update(f.world);
    near(replay.playback().player().x, 100, "recorded death returns to spawn");
    require(!replay.playback().progress().hasRelic(), "recorded death clears relic");
    require(replay.playback().scene().view<RemotePlayer>().empty(),
            "historical disconnect removes peer");
    require(liveEffects == 0, "playback dispatch never enters live event manager");
    near(f.world.player().x, 1200, "playback never overwrites live world");
    replay.controls().raise(PlaybackControlEvent{1, true});
    replay.update(f.world);
    replay.controls().raise(StopPlaybackEvent{});
    replay.update(f.world);
    require(!replay.playing(), "stop works during paused playback");
    replay.controls().raise(StartRecordingEvent{});
    replay.update(f.world);
    f.advance(60'000'001);
    replay.captureFrame(f.world);
    require(!replay.recording(), "recording stops visibly at duration cap");
}

void replayCatchesUpAfterSlowRender() {
    Fixture f;
    RelicRunReplay replay(f.time);
    replay.controls().raise(StartRecordingEvent{});
    replay.update(f.world);
    for (int i = 0; i < 1100; ++i) {
        f.clock.advance(100'000); // 100 microseconds between observed state frames
        f.world.scene().get<Transform>(kLocalPlayer).x = 100 + i * .1f;
        replay.captureFrame(f.world);
    }
    replay.controls().raise(StopRecordingEvent{});
    replay.update(f.world);
    replay.controls().raise(StartPlaybackEvent{});
    replay.update(f.world);
    f.clock.advance(110'000'000); // one slow outer frame spans all recorded samples
    replay.update(f.world);
    near(replay.playback().player().x, 209.9f,
         "slow playback frame shows the state at the playhead without a dispatch backlog");
}
} // namespace

int main() {
    try {
        eventDrivenGameplay();
        lethalContactWinsOverReward();
        bridgeChangesPhysics();
        replayIsHistoricalAndIsolated();
        replayCatchesUpAfterSlowRender();
        std::cout << "Relic Run event gameplay, bridge physics and isolated replay passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
