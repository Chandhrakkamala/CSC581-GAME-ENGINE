// Tests for the Vampire Survivors game rules (no window, no networking).
#include "VampireWorld.hpp"

#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using engine::net::EntityState;
using namespace vampire;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

EntityState playerAt(uint32_t id, float x, float y, bool alive = true, bool paused = false) {
    EntityState p;
    p.id = id;
    p.kind = engine::net::EntityKind::Player;
    p.x = x;
    p.y = y;
    p.width = kSurvivorSize;
    p.height = kSurvivorSize;
    PlayerStatus s;
    s.alive = alive;
    s.paused = paused;
    p.extra = encodeStatus(s);
    return p;
}

void statusRoundTrip() {
    PlayerStatus s;
    s.facingX = 0.707f;
    s.facingY = -0.707f;
    s.hop = 12.5f;
    s.alive = false;
    s.paused = true;
    s.survivalSeconds = 23.456;
    s.speed = 2.0;
    const PlayerStatus d = decodeStatus(encodeStatus(s));
    expect(std::fabs(d.facingX - 0.707f) < 0.001f && std::fabs(d.facingY + 0.707f) < 0.001f, "facing");
    expect(std::fabs(d.hop - 12.5f) < 0.01f, "hop");
    expect(!d.alive && d.paused, "alive and paused flags");
    expect(std::fabs(d.survivalSeconds - 23.456) < 0.001, "survival time");
    expect(std::fabs(d.speed - 2.0) < 0.001, "speed");
}

void unknownStatusFieldsAreIgnored() {
    const PlayerStatus d = decodeStatus("alive=1 future=42 time=5");
    expect(d.alive && std::fabs(d.survivalSeconds - 5.0) < 0.001, "known fields still read");
}

void twoSharedBatsAreReported() {
    const BatSwarm swarm;
    const auto states = swarm.states();
    expect(states.size() == 2, "exactly two bats");
    for (const EntityState& bat : states) expect(isBat(bat), "bat states are recognized as bats");
    expect(!isBat(playerAt(1, 0, 0)), "players are not bats");
}

void batsChaseTheNearestPlayer() {
    BatSwarm swarm;  // bat 0 starts top-right (1650, 220), bat 1 bottom-left (230, 900)
    const std::vector<EntityState> players{playerAt(1, 1500, 250), playerAt(2, 300, 850)};
    swarm.update(0.016f, players);
    expect(swarm.targetOf(0) == 1u, "top-right bat chases the player near it");
    expect(swarm.targetOf(1) == 2u, "bottom-left bat chases the other player");
}

void batsMoveTowardTheirTarget() {
    BatSwarm swarm;
    const float startX = swarm.states()[0].x;
    swarm.update(1.0f, {playerAt(1, 200, 220)});  // far to the left of bat 0
    const EntityState bat = swarm.states()[0];
    expect(bat.x < startX, "bat moved toward the player");
    expect(std::fabs(std::hypot(bat.velocityX, bat.velocityY) - kBatSpeed) < 0.5f, "bat flies at bat speed");
}

void caughtAndPausedPlayersAreIgnored() {
    BatSwarm swarm;
    const std::vector<EntityState> players{
        playerAt(1, 1600, 230, /*alive=*/false),               // right next to bat 0, but caught
        playerAt(2, 1550, 240, /*alive=*/true, /*paused=*/true), // right next to bat 0, but paused
        playerAt(3, 900, 540),                                   // farther, but eligible
    };
    swarm.update(0.016f, players);
    expect(swarm.targetOf(0) == 3u, "bats skip caught and paused players");
}

void batsReturnHomeWhenNobodyCanBeChased() {
    BatSwarm swarm;
    const EntityState home = swarm.states()[0];
    for (int i = 0; i < 60; ++i) swarm.update(0.05f, {playerAt(1, 900, 540)});  // pulled away
    const EntityState away = swarm.states()[0];
    expect(std::hypot(away.x - home.x, away.y - home.y) > 100.0f, "bat left home while chasing");

    for (int i = 0; i < 400; ++i) swarm.update(0.05f, {playerAt(1, 900, 540, /*alive=*/false)});
    const EntityState back = swarm.states()[0];
    expect(!swarm.targetOf(0).has_value(), "no target once everyone is caught");
    expect(std::hypot(back.x - home.x, back.y - home.y) < 6.0f, "bat flew back to its spawn point");
    expect(back.velocityX == 0.0f && back.velocityY == 0.0f, "and stopped there");
}

void batsDoNotMoveWithZeroDt() {
    BatSwarm swarm;
    const EntityState before = swarm.states()[0];
    swarm.update(0.0f, {playerAt(1, 900, 540)});  // e.g. offline and paused
    const EntityState after = swarm.states()[0];
    expect(after.x == before.x && after.y == before.y, "dt 0 (paused) keeps bats still");
}

void touchingABatIsDetected() {
    BatSwarm swarm;
    const EntityState bat = swarm.states()[0];
    engine::Entity survivor(bat.x + 10.0f, bat.y + 10.0f, kSurvivorSize, kSurvivorSize, SDL_Color{});
    expect(touches(survivor, bat), "overlapping survivor is caught");
    survivor.x = bat.x - 500.0f;
    expect(!touches(survivor, bat), "distant survivor is safe");
}

void playersSpawnApart() {
    for (uint32_t a = 1; a <= 6; ++a) {
        for (uint32_t b = a + 1; b <= 6; ++b) {
            const SDL_FPoint pa = spawnPoint(a), pb = spawnPoint(b);
            expect(std::hypot(pa.x - pb.x, pa.y - pb.y) >= kSurvivorSize, "spawn points do not overlap");
        }
    }
}

} // namespace

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests{
        {"status: round trip", statusRoundTrip},
        {"status: unknown fields ignored", unknownStatusFieldsAreIgnored},
        {"bats: two shared bats", twoSharedBatsAreReported},
        {"bats: chase the nearest player", batsChaseTheNearestPlayer},
        {"bats: move toward target", batsMoveTowardTheirTarget},
        {"bats: ignore caught and paused players", caughtAndPausedPlayersAreIgnored},
        {"bats: return home when nobody is eligible", batsReturnHomeWhenNobodyCanBeChased},
        {"bats: still when dt is 0", batsDoNotMoveWithZeroDt},
        {"collision: touching a bat", touchingABatIsDetected},
        {"level: spawn points apart", playersSpawnApart},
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
