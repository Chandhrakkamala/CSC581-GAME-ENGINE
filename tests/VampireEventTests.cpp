// Milestone 4 game tests: the Vampire Survivors rules as events, the night
// director, and the death-triggered kill-cam. Headless; the "network" is two
// function calls, so the server/client flow runs without sockets.
#include "VampireGame.hpp"

#include "engine/net/GameServer.hpp"
#include "engine/net/NetworkSession.hpp"

#include <atomic>
#include <chrono>
#include <thread>

#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace vampire;
using namespace engine::event;
using engine::net::EntityState;
using engine::net::Message;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr float kDt = 1.0f / 60.0f;
std::int64_t usAt(int frame) { return static_cast<std::int64_t>(frame) * 16667; }

Transform& me(VampireWorld& w) { return w.scene().get<Transform>(kLocalPlayer); }
void placeInPit(VampireWorld& w) {
    me(w).x = kPitArea.x + 100;
    me(w).y = kPitArea.y + 100;
    w.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
}

struct Clock {
    engine::time::Timeline real{engine::time::systemClock()};
    engine::time::Timeline game{real, engine::time::kGameTicAtNormalSpeed};
};

// ---- rules ------------------------------------------------------------------------------------

void rulesJudgeCollisionDeathSpawn() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    std::vector<std::string> log;
    events.subscribe<CollisionEvent>([&](const CollisionEvent& e) { log.push_back("collision:" + std::to_string(e.a)); });
    events.subscribe<DeathEvent>([&](const DeathEvent& e) { log.push_back("death:" + e.cause); });
    events.subscribe<SpawnEvent>([&](const SpawnEvent& e) { log.push_back("spawn:" + e.kind); });

    placeInPit(world);
    rules.update(1.0, {world.localState(0, 1)});
    events.dispatchDue();
    const std::vector<std::string> expected{"collision:1", "death:pit", "spawn:survivor"};
    expect(log == expected, "pit must give collision, death, spawn in that order (got " + std::to_string(log.size()) + " events)");
    expect(rules.deathsJudged() == 1, "one death judged");

    // The client has not teleported yet and reports the same position: no second death.
    rules.update(1.1, {world.localState(0, 1)});
    events.dispatchDue();
    expect(log.size() == 3, "immunity prevents a double death");
}

void rulesIgnorePausedAndHoppingPlayers() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    int deaths = 0;
    events.subscribe<DeathEvent>([&](const DeathEvent&) { ++deaths; });

    placeInPit(world);
    auto& s = world.scene().get<Survivor>(kLocalPlayer);
    s.paused = true;   // watching a kill-cam
    rules.update(1.0, {world.localState(0, 1)});
    events.dispatchDue();
    expect(deaths == 0, "a paused (kill-cam) player is not judged");
    s.paused = false;
    s.hop = 30.0f;     // in the air over the pit
    rules.update(2.0, {world.localState(0, 1)});
    events.dispatchDue();
    expect(deaths == 0, "a hopping player clears the pit");
}

void nightDirectorPunishesStandingStill() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    std::vector<SpawnEvent> spawns;
    events.subscribe<SpawnEvent>([&](const SpawnEvent& e) { if (e.kind.rfind("guide:", 0) == 0) spawns.push_back(e); });
    world.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    const std::size_t before = world.batCount();

    double t = 0;
    for (; t < 2.5; t += 0.1) { rules.update(t, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(spawns.empty(), "no guide before the player has stood still long enough");
    for (; t < 4.0; t += 0.1) { rules.update(t, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(spawns.size() == 1, "standing still ~3 s sends one guide");
    expect(world.scene().view<Guide>().size() == 1 && world.batCount() == before, "the Spawn handler adds a guide (not a bat) to the world");
    for (; t < 7.0; t += 0.1) { rules.update(t, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(spawns.size() == 1, "one guide per player at a time");
}

void movingPlayersAreNotPunished() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    int bats = 0;
    events.subscribe<SpawnEvent>([&](const SpawnEvent& e) { if (e.kind.rfind("guide:", 0) == 0) ++bats; });
    world.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    events.raise(InputEvent{1, "move_x", 1.0f});
    events.dispatchDue();
    for (double t = 0; t < 12.0; t += 0.1) { rules.update(t, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(bats == 0, "a moving player attracts no bat");
    expect(!rules.isIdle(1), "not idle while an axis is held");
}

// ---- offline kill-cam ---------------------------------------------------------------------------

void offlineKillCamReplaysTheLastSecondsExactly() {
    Clock c;
    GameConfig config;
    config.offline = true;
    VampireGame game(c.game, config);
    const Transform start = me(game.world());

    // Walk for a while, then right into the pit.
    Controls walk;
    int frame = 0;
    me(game.world()).x = kPitArea.x - 250;
    me(game.world()).y = kPitArea.y + 100;
    game.world().scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    walk.moveX = 1.0f;
    bool died = false, sawReplay = false;
    for (; frame < 1200; ++frame) {
        game.tick(kDt, usAt(frame), walk, false);
        died = died || game.deathsSeen() > 0;
        if (game.replaying()) {
            sawReplay = true;
            expect(game.replay().isPlaying(), "replaying() mirrors the controller");
        }
        if (died && !game.replaying() && sawReplay) break;
    }
    expect(died, "walking into the pit kills the player");
    expect(game.lastDeathCause() == "pit", "cause is the pit");
    expect(sawReplay && game.killCams() == 1, "the death started exactly one kill-cam, with no key press");
    const auto& report = game.replay().lastReport();
    expect(report.ran && report.completed, "the kill-cam played to its end");
    expect(report.effectsMatch, "the replay regenerated the same effects: " + report.firstMismatch);
    expect(report.expectedEffects >= 3, "collision, death and spawn were part of the replay");
    // Back in the live world: at the spawn point, keys not stuck, recording again.
    expect(!game.replaying(), "kill-cam finished");
    expect(me(game.world()).x != kPitArea.x - 250, "live world restored to the respawned state, not the pit");
    const auto& spawn = game.world().scene().get<Transform>(startSpawnFor(1));
    (void)start;
    for (int i = 0; i < 3; ++i, ++frame) game.tick(kDt, usAt(frame), Controls{}, false);
    expect(std::abs(me(game.world()).x - spawn.x) < 1.0f && std::abs(me(game.world()).y - spawn.y) < 1.0f,
           "after the kill-cam the survivor stands at its spawn and the held key did not stick");
    expect(game.replay().isRecording(), "recording resumes after the kill-cam");
}

void guideVanishesWhenThePlayerMoves() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    std::vector<std::string> log;
    events.subscribe<DeathEvent>([&](const DeathEvent& e) { log.push_back(e.cause + ":" + std::to_string(e.entity)); });
    world.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    const std::size_t before = world.batCount();

    double t = 0;
    for (; t < 4.0; t += 0.1) { rules.update(t, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(rules.hasGuide(1) && world.scene().view<Guide>().size() == 1, "a guide is talking to the still player");
    uint32_t guideId = 0;
    for (auto id : world.scene().view<Guide>()) guideId = static_cast<uint32_t>(id);
    expect(world.scene().get<Guide>(guideId).owner == 1, "it belongs to that player");
    const auto& colour = world.scene().get<engine::object::Renderable>(guideId).color;
    expect(colour.r == kGuideColor.r && colour.g == kGuideColor.g, "the guide has its own colour");
    expect(world.batCount() == before, "and it is not a bat");

    events.raise(InputEvent{1, "move_x", 1.0f});   // the player moves
    events.dispatchDue();
    rules.update(t, {world.localState(0, 1)});
    events.dispatchDue();
    expect(world.scene().view<Guide>().empty() && !rules.hasGuide(1), "moving removes the guide");
    expect(log.size() == 1 && log[0] == "released:" + std::to_string(guideId), "removal is a Death event for the guide");
    // Moving on and stopping again sends a new one only after another 3 s.
    events.raise(InputEvent{1, "move_x", 0.0f});
    events.dispatchDue();
    for (double u = t; u < t + 2.0; u += 0.1) { rules.update(u, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(!rules.hasGuide(1), "not again straight away");
    for (double u = t + 2.0; u < t + 4.0; u += 0.1) { rules.update(u, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(rules.hasGuide(1), "a still player gets a guide again");
}

void levelBatsLeaveAStillPlayerAndTakeOverWhenItMoves() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    world.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    auto targets = [&] {
        std::size_t n = 0;
        for (auto id : world.scene().view<Bat>()) if (world.scene().get<Bat>(id).target == 1) ++n;
        return n;
    };
    // Standing still (before the guide): the level's bats do not chase.
    for (double t = 0; t < 2.0; t += 1.0 / 60) {
        rules.update(t, {world.localState(0, 1)});
        events.dispatchDue();
        world.simulateShared(1.0f / 60, static_cast<std::int64_t>(t * 1e6), {world.localState(0, 1)});
    }
    expect(targets() == 0, "the level's bats leave a still player alone");
    events.raise(InputEvent{1, "move_y", 1.0f});
    events.dispatchDue();
    rules.update(2.0, {world.localState(0, 1)});
    events.dispatchDue();
    world.simulateShared(1.0f / 60, 2'000'000, {world.localState(0, 1)});
    expect(targets() == world.batCount(), "once the player moves the level's bats take over the chase");
}

void guideIsHarmless() {
    Clock c;
    EventManager events(c.game);
    VampireWorld world(true, true);
    world.assignPlayer(1);
    GameRules rules(events, world);
    int deaths = 0;
    events.subscribe<DeathEvent>([&](const DeathEvent&) { ++deaths; });
    world.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    const auto& at = me(world);
    expect(world.addGuide(kBatIdBase + 50, at.x, at.y, 0.0f, 1), "guide added right on top of the player");
    for (double t = 0; t < 1.0; t += 0.1) { rules.update(t, {world.localState(0, 1)}); events.dispatchDue(); }
    expect(deaths == 0, "a guide never hurts the player it talks to");
    expect(world.removeBat(kBatIdBase + 50) && !world.scene().contains(kBatIdBase + 50), "removeBat takes it out");
}

void clientsDropAGuideTheServerRemoved() {
    VampireWorld server(true, false), client(false, true);
    client.assignPlayer(1);
    server.addGuide(kBatIdBase + 60, 500, 500, 0.0f, 1);
    client.applySnapshot(server.sharedStates());
    expect(client.scene().contains(kBatIdBase + 60) && client.scene().find<Guide>(kBatIdBase + 60), "the client shows the guide");
    expect(!client.scene().find<Bat>(kBatIdBase + 60), "as a guide, not a bat");
    const auto& colour = client.scene().get<engine::object::Renderable>(kBatIdBase + 60).color;
    expect(colour.g == kGuideColor.g && colour.b == kGuideColor.b, "with its colour");
    server.removeBat(kBatIdBase + 60);
    client.applySnapshot(server.sharedStates());
    expect(!client.scene().contains(kBatIdBase + 60), "and removes it when the server no longer sends it");
}

void onlyTheDeadPlayerSeesTheKillCam() {
    Clock c;
    VampireWorld serverWorld(true, false);
    std::vector<Message> toClients, toServer[2];
    VampireAuthority authority(serverWorld, [&](const Message& m) { toClients.push_back(m); });
    VampireGame a(c.game, GameConfig{}, [&](const Message& m) { toServer[0].push_back(m); });
    VampireGame b(c.game, GameConfig{}, [&](const Message& m) { toServer[1].push_back(m); });
    a.assignPlayer(2);
    b.assignPlayer(3);
    placeInPit(b.world());                       // only player 3 stands in the pit
    float watchedMaxDrift = 0.0f;
    Controls walk;
    walk.moveX = 1.0f;
    for (int f = 0; f < 600; ++f) {
        for (const auto& m : toClients) { a.receiveEvent(m); b.receiveEvent(m); }
        toClients.clear();
        a.tick(kDt, usAt(f), Controls{}, false);   // player 2 is somewhere safe
        b.tick(kDt, usAt(f), Controls{}, false);
        for (const auto& m : toServer[0]) authority.receive(2, m);
        for (const auto& m : toServer[1]) authority.receive(3, m);
        toServer[0].clear(); toServer[1].clear();
        authority.tick(kDt, usAt(f), {a.reportedState(), b.reportedState()});
        if (b.replaying()) {
            const auto& spawn = b.world().scene().get<Transform>(startSpawnFor(3));
            const auto reported = b.reportedState();
            watchedMaxDrift = std::max({watchedMaxDrift, std::abs(reported.x - spawn.x), std::abs(reported.y - spawn.y)});
            expect(decodeStatus(reported.extra).paused, "and marked paused");
        }
    }
    expect(b.killCams() == 1 && b.deathsSeen() == 1, "the player who died sees one kill-cam");
    expect(watchedMaxDrift < 1.0f, "while watching, player 3 is reported standing at the respawn point, not running through the replay");
    expect(a.deathsSeen() == 0, "the other player was not told they died");
    expect(a.killCams() == 0, "and does NOT see a kill-cam while still playing");
}

void killCamReplaysAGuideInTheWindow() {
    // Stand still until the director sends a guide, then walk into the pit: the
    // kill-cam must replay the guide's Spawn and its release exactly.
    Clock c;
    GameConfig config;
    config.offline = true;
    VampireGame game(c.game, config);
    me(game.world()).x = kPitArea.x - 250;
    me(game.world()).y = kPitArea.y + 100;
    game.world().scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
    bool sawGuide = false, sawCall = false;
    int frame = 0;
    for (; frame < 60 * 5; ++frame) {   // stand still
        game.tick(kDt, usAt(frame), Controls{}, false);
        sawGuide = sawGuide || !game.world().scene().view<Guide>().empty();
        sawCall = sawCall || game.takeGuideCall();
    }
    expect(sawGuide, "the director sent a guide to the still player");
    expect(sawCall, "and the client was told to call out (the sound plays)");
    Controls walk;
    walk.moveX = 1.0f;
    for (; frame < 60 * 40; ++frame) {
        game.tick(kDt, usAt(frame), walk, false);
        if (game.killCams() >= 1 && !game.replaying()) break;
    }
    expect(game.killCams() >= 1, "walking into the pit started the kill-cam");
    const auto& report = game.replay().lastReport();
    expect(report.completed && report.effectsMatch, "kill-cam with a guide replayed exactly: " + report.firstMismatch);
}

void killCamHasNoManualControls() {
    // Nothing in the game raises or reacts to a key for replay; the only trigger is the survivor's own Spawn.
    Clock c;
    GameConfig config;
    config.offline = true;
    VampireGame game(c.game, config);
    for (int f = 0; f < 120; ++f) game.tick(kDt, usAt(f), Controls{}, false);
    expect(game.replay().isRecording() && game.killCams() == 0, "records quietly, never replays on its own");
}

// ---- online (server judges, bridge carries events) -----------------------------------------------

struct Pair {
    Clock c;
    VampireWorld serverWorld{true, false};
    std::vector<Message> toServer, toClient;
    std::vector<EntityState> shared;      // what the server published last tick, baseline included
    bool dropEvents = false;              // simulate lost server events
    std::unique_ptr<VampireAuthority> authority;
    std::unique_ptr<VampireGame> client;
    Pair() {
        authority = std::make_unique<VampireAuthority>(serverWorld, [this](const Message& m) { toClient.push_back(m); });
        client = std::make_unique<VampireGame>(c.game, GameConfig{}, [this](const Message& m) { toServer.push_back(m); });
        client->assignPlayer(1);
    }
    void step(int frame, const Controls& controls) {
        if (!dropEvents) for (const auto& m : toClient) client->receiveEvent(m);
        toClient.clear();
        client->tick(kDt, usAt(frame), controls, false);
        for (const auto& m : toServer) authority->receive(1, m);
        toServer.clear();
        client->applySnapshot(shared);
        shared = authority->tick(kDt, usAt(frame), {client->reportedState()});
    }
};

void serverJudgesAndClientsKillCam() {
    Pair p;
    placeInPit(p.client->world());
    bool sawPaused = false;
    for (int f = 0; f < 600 && !(p.client->killCams() >= 1 && !p.client->replaying()); ++f) {
        p.step(f, Controls{});
        if (p.client->replaying()) {
            const auto status = decodeStatus(p.client->reportedState().extra);
            sawPaused = sawPaused || status.paused;
        }
    }
    expect(p.authority->rules().deathsJudged() == 1, "the SERVER judged exactly one death");
    expect(p.client->deathsSeen() == 1, "the client learned of it through a Death event from the server");
    expect(p.client->lastDeathCause() == "pit", "cause travelled with the event");
    expect(p.client->killCams() == 1 && !p.client->replaying(), "kill-cam ran once and finished");
    expect(sawPaused, "while watching, the client reports itself paused so the server cannot kill it");
    expect(p.client->replay().lastReport().completed, "kill-cam completed");
    const auto& spawn = p.client->world().scene().get<Transform>(startSpawnFor(1));
    expect(std::abs(me(p.client->world()).x - spawn.x) < 1.0f, "client is at the spawn the server chose");
    expect(p.authority->rules().deathsJudged() == 1, "no second death while watching the kill-cam");
}

void clientsCannotAnnounceDeaths() {
    Pair p;
    for (int f = 0; f < 5; ++f) p.step(f, Controls{});
    p.toServer.clear();
    p.client->events().raise(DeathEvent{1, 0, "forged"});
    p.client->events().raise(SpawnEvent{1, "bat", 0, 0});
    p.client->events().dispatchDue();
    for (const auto& m : p.toServer) expect(m.field(3) != "death" && m.field(3) != "spawn", "client sent " + m.field(3));
    expect(p.toServer.empty(), "Death and Spawn are ToClients events: a client never sends them");
}

void clientInputReachesTheServerAsAnEvent() {
    Pair p;
    int remoteInputs = 0;
    p.authority->events().subscribe<InputEvent>([&](const InputEvent& e) {
        const auto* info = p.authority->events().currentInfo();
        if (info->origin == Origin::Remote && info->source == 1 && e.playerId == 1) ++remoteInputs;
    });
    Controls c;
    c.moveX = 1.0f;
    for (int f = 0; f < 5; ++f) p.step(f, c);
    expect(remoteInputs >= 1, "the server handled the client's Input event as a Remote event from player 1");
    expect(!p.authority->rules().isIdle(1), "so the night director knows this player is moving");
}

Message makeEvent(const EventTypeRegistry& registry, const std::any& payload, std::uint32_t source, std::uint64_t seq) {
    Message m;
    m.type = engine::net::msg::Event;
    m.fields = {std::to_string(source), std::to_string(seq), "1", registry.find(std::type_index(payload.type()))->name};
    const auto tokens = registry.serialize(payload);
    for (const auto& t : *tokens) m.fields.push_back(t);
    return m;
}

void serverValidatesInputPayloads() {
    Pair p;
    for (int f = 0; f < 5; ++f) p.step(f, Controls{});
    const auto& registry = p.client->registry();
    std::uint64_t seq = 100;
    auto send = [&](const InputEvent& e) {
        p.authority->receive(1, makeEvent(registry, std::any(e), 1, ++seq));
        p.shared = p.authority->tick(kDt, usAt(1000 + static_cast<int>(seq)), {p.client->reportedState()});
    };
    send(InputEvent{2, "move_x", 1.0f});       // honest envelope, but claims to be player 2
    expect(p.authority->bridge().stats().unauthorized == 1, "the engine bound the payload to its sender");
    send(InputEvent{1, "teleport", 1.0f});     // unknown action
    send(InputEvent{1, "move_x", 50.0f});      // out of range
    send(InputEvent{1, "hop", 0.5f});          // a flag must be 0 or 1
    expect(p.authority->rules().rejectedInputs() == 3, "unknown action, out-of-range value and bad flag were rejected by the rules");
    expect(p.authority->rules().isIdle(1), "none of that moved the player");
    send(InputEvent{1, "move_x", 1.0f});
    expect(!p.authority->rules().isIdle(1) && p.authority->rules().rejectedInputs() == 3, "a valid input is accepted");

    // A player who is watching a kill-cam is not in the live world: movement is ignored.
    EntityState watching = p.client->reportedState();
    PlayerStatus status = decodeStatus(watching.extra);
    status.paused = true;
    watching.extra = encodeStatus(status);
    p.authority->tick(kDt, usAt(2000), {watching});
    p.authority->receive(1, makeEvent(registry, std::any(InputEvent{1, "move_y", 1.0f}), 1, ++seq));
    p.authority->tick(kDt, usAt(2001), {watching});
    expect(p.authority->rules().rejectedInputs() == 4, "movement from a player in a kill-cam is ignored");
}

void lostEventsAreRecoveredFromTheBaseline() {
    Pair p;
    for (int f = 0; f < 30; ++f) p.step(f, Controls{});   // joined and baselined while safe
    placeInPit(p.client->world());
    p.dropEvents = true;                       // from now on every Death/Spawn announcement is lost
    for (int f = 30; f < 430; ++f) p.step(f, Controls{});
    expect(p.authority->rules().deathsJudged() == 1, "the server judged exactly one death (judged " +
           std::to_string(p.authority->rules().deathsJudged()) + ")");
    expect(p.client->killCams() == 0, "the client never heard about it through events");
    expect(p.client->recoveredDeaths() == 1, "but it caught up from the baseline in the snapshot");
    const auto& spawn = p.client->world().scene().get<Transform>(startSpawnFor(1));
    expect(std::abs(me(p.client->world()).x - spawn.x) < 1.0f, "and is at the spawn the server chose");
}

void lateJoinAndRejoinDoNotReplayOldDeaths() {
    Pair p;
    placeInPit(p.client->world());
    for (int f = 0; f < 300; ++f) p.step(f, Controls{});
    expect(p.authority->rules().deathsJudged() == 1 && p.client->killCams() == 1, "one real death, one kill-cam");
    // A new process joins later (or the client reconnects) with the same id.
    Clock c;
    VampireGame late(c.game, GameConfig{}, [](const Message&) {});
    late.assignPlayer(1);
    const float x = 300.0f;
    me(late.world()).x = x;
    for (int f = 0; f < 300; ++f) {
        late.applySnapshot(p.shared);
        late.tick(kDt, usAt(5000 + f), Controls{}, false);
    }
    expect(late.recoveredDeaths() == 0 && late.killCams() == 0, "the baseline is adopted, not replayed");
    expect(std::abs(me(late.world()).x - x) < 1.0f, "a late joiner is not teleported");
    // The persistent state (bats, guides) comes from the same snapshot, not from past events.
    expect(late.world().batCount() == p.authority->rules().isIdle(1) * 0 + p.client->world().batCount(),
           "the late joiner sees the same bats the server has");
}


// ---- the same flow over real ZeroMQ sockets ---------------------------------------------------------

void realSocketsKillCam() {
    using namespace std::chrono_literals;
    engine::net::ServerConfig sc;
    sc.bindAddress = "127.0.0.1"; sc.verbose = false;
    sc.ports = {5870, 5871, 5970, 6070, 6170};
    sc.levelVersion = kLevelVersion; sc.clientTimeoutMs = 2000;
    VampireWorld serverWorld(true, false);
    sc.platforms = linearPlatformPaths(serverWorld.scene());
    engine::net::GameServer server(sc);
    VampireAuthority authority(serverWorld, [&server](const Message& m) { server.publishEvent(m); });
    server.setEventHandler([&authority](std::uint32_t id, const Message& m) { authority.receive(id, m); });
    server.setSimulation([&authority](float dt, std::int64_t t, const std::vector<EntityState>& players) {
        return authority.tick(dt, t, players);
    });
    std::thread serverThread([&server] { server.run(); });

    Clock c;
    engine::net::SessionConfig cc;
    cc.bindAddress = "127.0.0.1"; cc.levelVersion = kLevelVersion;
    cc.ports = sc.ports;
    auto session = engine::net::makeClientSession(cc);
    VampireGame game(c.game, GameConfig{}, [&session](const Message& m) { session->sendEvent(m); });
    session->start(c.game);

    bool ok = false;
    const auto end = std::chrono::steady_clock::now() + 8s;
    bool placed = false;
    int frame = 0;
    while (std::chrono::steady_clock::now() < end) {
        game.assignPlayer(session->localId());
        for (const auto& m : session->drainEvents()) game.receiveEvent(m);
        game.applySnapshot(session->remoteEntities());
        if (game.world().networkId() != 0 && !placed) { placeInPit(game.world()); placed = true; }
        game.tick(kDt, c.game.getTime(), Controls{}, false);
        if (game.world().networkId() != 0) session->setLocalState(game.reportedState());
        ++frame;
        if (game.killCams() >= 1 && !game.replaying()) { ok = true; break; }
        std::this_thread::sleep_for(8ms);
    }
    session->stop();
    server.stop();
    serverThread.join();
    expect(ok, "over real sockets: server judged the pit, Death+Spawn came back, the kill-cam ran");
    expect(game.deathsSeen() == 1, "exactly one death despite the server re-publishing events for a second");
    expect(game.replay().lastReport().completed, "kill-cam completed");
}

void realSocketsGuide() {
    using namespace std::chrono_literals;
    engine::net::ServerConfig sc;
    sc.bindAddress = "127.0.0.1"; sc.verbose = false;
    sc.ports = {5880, 5881, 5980, 6080, 6180};
    sc.levelVersion = kLevelVersion; sc.clientTimeoutMs = 2000;
    VampireWorld serverWorld(true, false);
    sc.platforms = linearPlatformPaths(serverWorld.scene());
    engine::net::GameServer server(sc);
    VampireAuthority authority(serverWorld, [&server](const Message& m) { server.publishEvent(m); });
    server.setEventHandler([&authority](std::uint32_t id, const Message& m) { authority.receive(id, m); });
    server.setSimulation([&authority](float dt, std::int64_t t, const std::vector<EntityState>& players) {
        return authority.tick(dt, t, players);
    });
    std::thread serverThread([&server] { server.run(); });

    Clock c;
    engine::net::SessionConfig cc;
    cc.bindAddress = "127.0.0.1"; cc.levelVersion = kLevelVersion; cc.ports = sc.ports;
    auto session = engine::net::makeClientSession(cc);
    VampireGame game(c.game, GameConfig{}, [&session](const Message& m) { session->sendEvent(m); });
    session->start(c.game);

    auto stalkers = [&] { return game.world().scene().view<Guide>().size(); };
    auto run = [&](std::chrono::milliseconds span, const Controls& controls, const std::function<bool()>& until) {
        const auto end = std::chrono::steady_clock::now() + span;
        while (std::chrono::steady_clock::now() < end) {
            game.assignPlayer(session->localId());
            for (const auto& m : session->drainEvents()) game.receiveEvent(m);
            game.applySnapshot(session->remoteEntities());
            game.tick(kDt, c.game.getTime(), controls, false);
            if (game.world().networkId() != 0) session->setLocalState(game.reportedState());
            if (until()) return true;
            std::this_thread::sleep_for(8ms);
        }
        return false;
    };
    const bool appeared = run(9s, Controls{}, [&] { return stalkers() > 0; });
    Controls walk; walk.moveX = 1.0f;
    const bool vanished = appeared && run(4s, walk, [&] { return stalkers() == 0; });
    session->stop();
    server.stop();
    serverThread.join();
    expect(appeared, "over real sockets: a still client sees a guide appear");
    expect(vanished, "over real sockets: it disappears when the client moves");
}

} // namespace

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests{
        {"rules: collision -> death -> spawn, no double death", rulesJudgeCollisionDeathSpawn},
        {"rules: paused and hopping players are not judged", rulesIgnorePausedAndHoppingPlayers},
        {"director: standing still summons a bat", nightDirectorPunishesStandingStill},
        {"director: moving players are left alone", movingPlayersAreNotPunished},
        {"director: the guide vanishes when the player moves", guideVanishesWhenThePlayerMoves},
        {"bats: level bats leave a still player, take over when it moves", levelBatsLeaveAStillPlayerAndTakeOverWhenItMoves},
        {"guide: is harmless", guideIsHarmless},
        {"replication: clients drop a removed guide", clientsDropAGuideTheServerRemoved},
        {"kill-cam: offline death replays exactly, automatically", offlineKillCamReplaysTheLastSecondsExactly},
        {"kill-cam: replays a guide the director sent", killCamReplaysAGuideInTheWindow},
        {"kill-cam: nothing replays unless the player dies", killCamHasNoManualControls},
        {"online: server judges, client kill-cams", serverJudgesAndClientsKillCam},
        {"online: a client cannot announce Death/Spawn", clientsCannotAnnounceDeaths},
        {"online: only the dead player sees the kill-cam", onlyTheDeadPlayerSeesTheKillCam},
        {"online: the server validates input payloads", serverValidatesInputPayloads},
        {"online: lost events are recovered from the baseline", lostEventsAreRecoveredFromTheBaseline},
        {"online: late join / rejoin adopt the baseline", lateJoinAndRejoinDoNotReplayOldDeaths},
        {"online: Input event reaches the server", clientInputReachesTheServerAsAnEvent},
        {"online: real sockets, death-triggered kill-cam", realSocketsKillCam},
        {"online: real sockets, guide appears and vanishes", realSocketsGuide},
    };
    int failures = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
            std::cout << "[PASS] " << name << std::endl;
        } catch (const std::exception& error) {
            ++failures;
            std::cout << "[FAIL] " << name << ": " << error.what() << std::endl;
        }
    }
    std::cout << (tests.size() - failures) << "/" << tests.size() << " passed" << std::endl;
    return failures == 0 ? 0 : 1;
}
