// Tests for the Vampire Survivors game rules (Milestone 3): the Scene-based
// level, the Part 2 objects and mechanics, replication into the scene, and
// the bats. No window, no networking.
#include "VampireWorld.hpp"

#include <cmath>
#include <functional>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using engine::net::EntityKind;
using engine::net::EntityState;
using engine::object::Collider;
using engine::object::MovementPath;
using engine::object::PreviousTransform;
using engine::object::Renderable;
using namespace vampire;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

constexpr float kDt = 1.0f / 120.0f;

Transform& me(VampireWorld& w) { return w.scene().get<Transform>(kLocalPlayer); }
void place(VampireWorld& w, float x, float y) {
    me(w).x = x;
    me(w).y = y;
    w.scene().get<Survivor>(kLocalPlayer).graceSeconds = 0.0;
}
Event run(VampireWorld& w, float seconds, Controls c = {}) {
    for (int i = 0; i < static_cast<int>(seconds / kDt); ++i) {
        const Event e = w.step(kDt, c, false);
        c.hop = false;  // a hop is a single key press
        if (e != Event::None) return e;
    }
    return Event::None;
}
bool at(const VampireWorld& w, ObjectId spawn) {
    const auto& t = w.scene().get<Transform>(kLocalPlayer);
    const auto& s = w.scene().get<Transform>(spawn);
    return t.x == s.x && t.y == s.y;
}
EntityState playerAt(uint32_t id, float x, float y, bool paused = false, bool grace = false) {
    EntityState p;
    p.id = id;
    p.kind = EntityKind::Player;
    p.x = x; p.y = y; p.width = kSurvivorSize; p.height = kSurvivorSize;
    PlayerStatus s;
    s.paused = paused;
    s.grace = grace;
    p.extra = encodeStatus(s);
    return p;
}
constexpr ObjectId kBat1 = kBatIdBase + 1;  // home (1000, 120), start yard
constexpr ObjectId kBat2 = kBatIdBase + 2;  // home (3400, 880), far yard

// ---- status ----

void statusRoundTrip() {
    PlayerStatus s;
    s.facingX = 0.707f; s.facingY = -0.707f; s.hop = 12.5f;
    s.paused = true; s.grace = true; s.survivalSeconds = 23.456; s.speed = 2.0; s.deaths = 7;
    const PlayerStatus d = decodeStatus(encodeStatus(s));
    expect(std::fabs(d.facingX - 0.707f) < 0.001f && std::fabs(d.facingY + 0.707f) < 0.001f, "facing");
    expect(std::fabs(d.hop - 12.5f) < 0.01f, "hop");
    expect(d.paused && d.grace, "paused and grace flags");
    expect(std::fabs(d.survivalSeconds - 23.456) < 0.001 && std::fabs(d.speed - 2.0) < 0.001, "time and speed");
    expect(d.deaths == 7, "deaths");
}

void unknownStatusFieldsAreIgnored() {
    const PlayerStatus d = decodeStatus("paused=1 future=42 time=5");
    expect(d.paused && std::fabs(d.survivalSeconds - 5.0) < 0.001, "known fields still read");
}

// ---- Part 2 objects in the scene ----

void spawnPointsAreHiddenAndSeparate() {
    VampireWorld w(true, true);
    const auto spawns = w.scene().view<SpawnPoint, Transform>();
    expect(spawns.size() >= 2, "multiple spawn points (four, one per player)");
    for (auto id : spawns) expect(!w.scene().find<Renderable>(id), "spawn points are not rendered");
    std::set<std::pair<float, float>> positions;
    for (uint32_t player = 1; player <= 4; ++player) {
        VampireWorld p(true, true);
        p.assignPlayer(player);
        expect(at(p, startSpawnFor(player)), "a player starts on its own spawn point");
        positions.insert({me(p).x, me(p).y});
    }
    expect(positions.size() == 4, "four players start in four different places");
}

void deathZonesAreHiddenTriggers() {
    VampireWorld w(true, true);
    const auto zones = w.scene().view<DeathZone, Transform>();
    expect(zones.size() == 2, "two death zones");
    for (auto id : zones) {
        expect(!w.scene().find<Renderable>(id), "death zones are not rendered");
        expect(w.scene().get<Collider>(id).trigger, "death zones are triggers, not walls");
    }
}

void staticPlatformsHaveDistinctLooks() {
    VampireWorld w(true, true);
    std::set<std::tuple<float, float, uint32_t, int>> kinds;
    for (auto id : w.scene().view<Collider, Transform, Renderable>()) {
        if (w.scene().get<Collider>(id).trigger || w.scene().find<SpriteVisual>(id)) continue;
        const auto& t = w.scene().get<Transform>(id);
        const auto* texture = w.scene().find<Texture>(id);
        expect(texture && texture->pattern != Pattern::Plain, "every static platform has a texture");
        kinds.insert({t.width, t.height, engine::net::packColor(w.scene().get<Renderable>(id).color),
                      static_cast<int>(texture->pattern)});
    }
    expect(kinds.size() >= 3, "at least three size/colour/texture combinations of static platforms");
}

void movingPlatformsUseTwoPatterns() {
    VampireWorld w(true, false);
    const auto& ferry = w.scene().get<MovementPath>(kSliderId);
    expect(ferry.startY == ferry.endY && ferry.startX != ferry.endX, "sliding block moves horizontally");
    float lastAngle = -1.0f;
    for (int64_t t : {0LL, 1'000'000LL, 2'500'000LL, 4'000'000LL}) {
        w.simulateShared(0.0f, t, {});
        const auto& stick = w.scene().get<SpinningStick>(kStickId);
        const SDL_FPoint tip = stick.tip();
        const float r = std::hypot(tip.x - stick.pivotX, tip.y - stick.pivotY);
        expect(std::fabs(r - stick.length) < 0.5f, "the stick's tip stays on a circle around the pivot");
        expect(stick.angle > lastAngle, "and keeps turning");
        lastAngle = stick.angle;
    }
    w.simulateShared(0.0f, 2'000'000, {});
    const float ferryY = w.scene().get<Transform>(kSliderId).y;
    expect(w.scene().get<Transform>(kSliderId).x > 1000.0f && ferryY == 600.0f, "sliding block advanced along x only");
}

void linearPathsMatchTheEngineServerPaths() {
    VampireWorld w(true, false);
    const auto paths = linearPlatformPaths(w.scene());
    expect(paths.size() == 1, "the sliding block is handed to the engine server");
    for (int64_t t : {0LL, 1'700'000LL, 5'300'000LL}) {
        w.simulateShared(0.0f, t, {});
        for (const auto& p : paths) {
            const EntityState e = p.stateAt(t);
            const auto& local = w.scene().get<Transform>(p.id);
            expect(std::fabs(e.x - local.x) < 0.01f && std::fabs(e.y - local.y) < 0.01f,
                   "server path and local MovementPath agree");
        }
    }
}

// ---- player mechanics ----

void keyboardMovesTheSurvivor() {
    VampireWorld w(true, true);
    place(w, 300, 640);
    run(w, 0.5f, Controls{1.0f, 0.0f, false});
    expect(me(w).x > 450.0f && me(w).y == 640.0f, "right moves right only");
    const float y = me(w).y;
    run(w, 0.25f, Controls{0.0f, -1.0f, false});
    expect(me(w).y < y - 80.0f, "up moves up");
}

void staticPlatformsBlockMovement() {
    VampireWorld w(true, true);
    place(w, 820, 310);  // just left of the tombstone at (900, 300)
    run(w, 0.5f, Controls{1.0f, 0.0f, false});
    expect(me(w).x == 900.0f - kSurvivorSize, "stopped against the tombstone");
}

void hopIsTheJump() {
    VampireWorld w(true, true);
    place(w, 300, 640);
    w.step(kDt, Controls{0, 0, true}, false);
    expect(w.scene().get<Survivor>(kLocalPlayer).airborne(), "space starts a hop");
    run(w, 1.5f);
    expect(!w.scene().get<Survivor>(kLocalPlayer).airborne(), "and lands again");
}

void pitTeleportsToOwnSpawn() {
    VampireWorld w(true, true);
    w.assignPlayer(2);
    place(w, 1850, 480);  // standing in the pit
    expect(run(w, 0.1f) == Event::FellIn, "falling into the pit is detected");
    expect(at(w, startSpawnFor(2)), "teleported to this player's start spawn");
}

void lawnAroundThePitIsSafe() {
    VampireWorld w(true, true);
    place(w, 1600, 860);  // on the grass just below the pit
    expect(run(w, 1.5f, Controls{1.0f, 0.0f, false}) == Event::None, "walking around the pit is safe");
    expect(me(w).x > 2100.0f, "and reaches the other side");
}

void runningHopClearsThePit() {
    VampireWorld walker(true, true);
    place(walker, 1680, 480);  // on the grass, just left of the pit
    expect(run(walker, 1.0f, Controls{1.0f, 0.0f, false}) == Event::FellIn, "walking into the pit kills");

    VampireWorld jumper(true, true);
    place(jumper, 1680, 480);
    expect(run(jumper, 1.3f, Controls{1.0f, 0.0f, true}) == Event::None, "a running hop clears the pit");
    expect(me(jumper).x > 2070.0f, "and lands on the far side");
}

void movingObstaclePushesTheSurvivor() {
    VampireWorld w(true, true);
    w.simulateShared(0.0f, 0, {});
    place(w, 1150, 600);  // standing still in the sliding block's path
    int64_t time = 0;
    for (int i = 0; i < 60; ++i) {
        time += static_cast<int64_t>(kDt * 1'000'000);
        w.simulateShared(kDt, time, {});
        w.step(kDt, {}, false);
    }
    const auto& block = w.scene().get<Transform>(kSliderId);
    expect(me(w).x > 1150.0f, "the block pushed the survivor along");
    expect(!engine::object::overlaps(me(w), block), "the survivor is never inside the block");
}

void movingObstacleBlocksMovement() {
    VampireWorld w(true, true);
    place(w, 1030, 500);  // just above the sliding block at its start (y 600)
    run(w, 0.3f, Controls{0.0f, 1.0f, false});
    expect(me(w).y == 600.0f - kSurvivorSize, "walking into the block stops at its edge");
}

void spinningStickMustBeHopped() {
    // At time 0 the stick points right from its pivot (2700, 420) to (2960, 420).
    VampireWorld standing(true, true);
    standing.simulateShared(0.0f, 0, {});
    place(standing, 2818, 388);  // centred on the bar
    expect(standing.step(kDt, {}, false) == Event::Hit, "the stick hits a survivor on the ground");
    expect(at(standing, startSpawnFor(0)), "and sends them back to their spawn");

    VampireWorld hopping(true, true);
    hopping.simulateShared(0.0f, 0, {});
    place(hopping, 2818, 388);
    expect(hopping.step(kDt, Controls{0, 0, true}, false) == Event::None, "a hopping survivor clears it");

    VampireWorld clear(true, true);
    clear.simulateShared(0.0f, 0, {});
    place(clear, 2818, 600);  // well below the bar
    expect(clear.step(kDt, {}, false) == Event::None, "away from the bar is safe");
}

void graveSendsToItsDesignatedSpawn() {
    VampireWorld w(true, true);
    w.assignPlayer(3);  // player 3's own spawn is spawn 3
    place(w, 1180, 860);  // standing in the open grave
    expect(run(w, 0.1f) == Event::FellIn, "the open grave is a working death zone");
    expect(at(w, kStartSpawnBase + 0), "it sends everyone to its designated spawn (spawn 1)");
    expect(!at(w, startSpawnFor(3)), "not to the player's own spawn");
}

void boundariesScrollTheCamera() {
    VampireWorld w(true, true);
    for (auto id : {kLeftBoundary, kRightBoundary}) {
        expect(w.scene().find<ScrollBoundary>(id) != nullptr, "boundary objects exist in the scene");
        expect(!w.scene().find<Renderable>(id), "boundaries are hidden");
    }
    const auto& pit = w.scene().get<Transform>(kPitZone);
    place(w, 220, 220);
    w.updateScroll();
    expect(w.camera().x == 0.0f, "camera starts at the left edge");
    expect(w.camera().project(pit).x == 1770.0f, "pit in view at the start");

    place(w, 900, 220);  // middle of the view, between the boundaries
    w.updateScroll();
    expect(w.camera().x == 0.0f, "no scrolling while inside the boundaries");

    place(w, 1400, 220);  // right edge 1464 pushes 120 px into the right boundary (starts at 1344)
    w.updateScroll();
    expect(w.camera().x == 120.0f, "touching the right boundary translates the view by the overlap");
    expect(w.scene().get<Transform>(kRightBoundary).x == 120.0f + kViewWidth * (1 - kScrollMargin),
           "the boundary moved with the view");

    place(w, 3000, 220);
    w.updateScroll();
    expect(w.camera().x == 3064.0f - kViewWidth * (1 - kScrollMargin), "the survivor stays at the right boundary");
    place(w, 3700, 220);
    w.updateScroll();
    expect(w.camera().x == kWorldWidth - kViewWidth, "scrolling stops at the end of the world");
    expect(w.camera().project(pit).x < 0.0f, "the pit has moved out of view");

    place(w, 220, 220);  // e.g. a respawn: back to the start
    w.updateScroll();
    expect(w.camera().x == 0.0f, "the left boundary scrolls the view back");
}

// ---- replication into the scene ----

void snapshotsBuildAndPruneTheScene() {
    VampireWorld client(false, true);
    client.assignPlayer(1);
    EntityState bat;
    bat.id = kBat1; bat.kind = EntityKind::Object; bat.x = 900; bat.y = 300; bat.width = 72; bat.height = 78;
    bat.extra = "seed=0.30";
    EntityState ferry;
    ferry.id = kSliderId; ferry.kind = EntityKind::Platform; ferry.x = 1200; ferry.y = 600; ferry.width = 120;
    ferry.height = 60;
    EntityState stick;
    stick.id = kStickId; stick.kind = EntityKind::Object; stick.extra = "angle=1.57080";
    client.applySnapshot({playerAt(1, 10, 10), playerAt(2, 400, 400), playerAt(3, 500, 500), bat, ferry, stick});
    expect(std::fabs(client.scene().get<SpinningStick>(kStickId).angle - 1.5708f) < 0.001f, "stick angle replicated");
    expect(std::fabs(client.scene().get<SpinningStick>(kStickId).tip().y - (420.0f + 260.0f)) < 0.5f,
           "client recomputes the stick from its angle");
    expect(client.remotePlayerCount() == 2, "two remote players, own echo skipped");
    expect(client.scene().find<Bat>(kBat1) && client.scene().get<Transform>(kBat1).x == 900.0f, "bat replicated");
    expect(client.scene().get<Transform>(kSliderId).x == 1200.0f, "moving obstacle position replicated");

    client.applySnapshot({playerAt(1, 10, 10), playerAt(2, 400, 400), bat, ferry});
    expect(client.remotePlayerCount() == 1, "a disconnected player is removed from the scene");
    client.applySnapshot({playerAt(2, 400, 400), playerAt(3, 520, 520), bat, ferry});
    expect(client.remotePlayerCount() == 2, "a rejoining player gets a fresh object");
}

void localStateCarriesStatus() {
    VampireWorld w(true, true);
    w.assignPlayer(3);
    const EntityState e = w.localState(4.5, 2.0);
    const PlayerStatus s = decodeStatus(e.extra);
    expect(e.id == 3 && e.kind == EntityKind::Player, "identity");
    expect(s.grace && std::fabs(s.survivalSeconds - 4.5) < 0.01 && std::fabs(s.speed - 2.0) < 0.01, "status");
}

// ---- bats ----

void batsChaseTheNearestPlayer() {
    VampireWorld w(true, false);
    w.simulateShared(0.016f, 0, {playerAt(1, 1100, 200), playerAt(2, 3300, 800)});
    expect(w.scene().get<Bat>(kBat1).target == 1u, "start-yard bat chases the player near it");
    expect(w.scene().get<Bat>(kBat2).target == 2u, "far-yard bat chases the other player");
}

void batsIgnorePausedAndProtectedPlayers() {
    VampireWorld w(true, false);
    w.simulateShared(0.016f, 0, {playerAt(1, 1010, 130, true), playerAt(2, 1020, 140, false, true),
                                 playerAt(3, 2000, 600)});
    expect(w.scene().get<Bat>(kBat1).target == 3u, "paused and just-respawned players are skipped");
}

void batsMoveTowardTheirTargetAndHome() {
    VampireWorld w(true, false);
    const float startX = w.scene().get<Transform>(kBat1).x;
    w.simulateShared(1.0f, 0, {playerAt(1, 200, 120)});
    const auto& body = w.scene().get<engine::object::Body>(kBat1);
    expect(w.scene().get<Transform>(kBat1).x < startX, "bat moved toward the player");
    expect(std::fabs(std::hypot(body.velocityX, body.velocityY) - kBatSpeed) < 0.5f, "at bat speed");
    for (int i = 0; i < 400; ++i) w.simulateShared(0.05f, 0, {playerAt(1, 200, 120, true)});
    const auto& t = w.scene().get<Transform>(kBat1);
    expect(std::hypot(t.x - 1000.0f, t.y - 120.0f) < 6.0f, "bat returns home when nobody can be chased");
    const Transform before = t;
    w.simulateShared(0.0f, 0, {playerAt(1, 200, 120)});
    expect(t.x == before.x && t.y == before.y, "dt 0 (paused) keeps bats still");
}

void batCatchRespawnsWithProtection() {
    VampireWorld w(true, true);
    const auto& bat = w.scene().get<Transform>(kBat1);
    place(w, bat.x + 4, bat.y + 4);
    expect(run(w, 0.05f) == Event::Caught, "touching a bat is detected");
    expect(at(w, startSpawnFor(0)) && w.scene().get<Survivor>(kLocalPlayer).graceSeconds > 0.0,
           "respawned with protection");
    me(w).x = bat.x + 4;
    me(w).y = bat.y + 4;
    expect(w.step(kDt, {}, false) == Event::None, "protected survivors are not caught");
}

} // namespace

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests{
        {"status: round trip", statusRoundTrip},
        {"status: unknown fields ignored", unknownStatusFieldsAreIgnored},
        {"level: spawn points hidden, one per player", spawnPointsAreHiddenAndSeparate},
        {"level: death zones hidden triggers", deathZonesAreHiddenTriggers},
        {"level: three distinct textured static platforms", staticPlatformsHaveDistinctLooks},
        {"level: horizontal block and circular spinning stick", movingPlatformsUseTwoPatterns},
        {"level: engine server paths match the scene", linearPathsMatchTheEngineServerPaths},
        {"player: keyboard movement", keyboardMovesTheSurvivor},
        {"player: blocked by static platforms", staticPlatformsBlockMovement},
        {"player: hop is the jump", hopIsTheJump},
        {"death zone: pit -> own spawn", pitTeleportsToOwnSpawn},
        {"death zone: open grave -> its designated spawn", graveSendsToItsDesignatedSpawn},
        {"death zone: lawn all around the pit is safe", lawnAroundThePitIsSafe},
        {"death zone: a running hop clears the pit", runningHopClearsThePit},
        {"moving obstacle: pushes the survivor", movingObstaclePushesTheSurvivor},
        {"moving obstacle: blocks movement", movingObstacleBlocksMovement},
        {"spinning stick: hop over it or go back", spinningStickMustBeHopped},
        {"scrolling: hidden boundaries move the camera", boundariesScrollTheCamera},
        {"replication: snapshot builds and prunes the scene", snapshotsBuildAndPruneTheScene},
        {"replication: local state carries status", localStateCarriesStatus},
        {"bats: chase the nearest player", batsChaseTheNearestPlayer},
        {"bats: ignore paused and protected players", batsIgnorePausedAndProtectedPlayers},
        {"bats: move toward target, return home, still at dt 0", batsMoveTowardTheirTargetAndHome},
        {"bats: catch respawns with protection", batCatchRespawnsWithProtection},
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
