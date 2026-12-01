// Space Invaders rules (Milestone 5, Section 3). No window.
#include "InvadersGame.hpp"

#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/input/InputPatterns.hpp"
#include "engine/time/Clock.hpp"
#include "engine/time/Timeline.hpp"

#include <iostream>
#include <set>
#include <string>

using namespace invaders;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { ++failures; std::cerr << "FAIL: " << what << '\n'; }
}

constexpr float kFrame = 1.0f / 60.0f;
constexpr std::int64_t ms = 1000;

struct Fixture {
    engine::time::ManualClock clock;
    engine::time::Timeline timeline{clock, 1000};
    engine::event::EventManager events{timeline};
    InvadersGame game{events, 7};
    void run(float seconds) {
        for (float t = 0; t < seconds; t += kFrame) game.update(kFrame);
    }
    const Bullet* firstPlayerBullet() const {
        const Bullet* found = nullptr;
        game.bullets().forEach([&](const Bullet& b) { if (!found && b.owner == Owner::Player) found = &b; });
        return found;
    }
    // Moves `alien` so the player's bullet runs into it on the next step.
    void putInPath(Alien& alien) {
        const Bullet* b = firstPlayerBullet();
        alien.x = b->x - kAlienWidth * 0.5f;
        alien.y = b->y - kAlienHeight * 0.75f;
    }
    void removeAllAliensBut(int keep) {
        auto& pool = game.aliensForTest();
        int seen = 0;
        pool.forEach([&](Alien& a) { if (seen++ != keep) pool.destroy(&a); });
    }
};

void startingWave() {
    Fixture f;
    check(f.game.aliens().size() == kAlienCount, "55 aliens");
    std::set<int> rows;
    f.game.aliens().forEach([&](const Alien& a) { rows.insert(a.row); });
    check(rows.size() == kAlienRows && rows.size() >= 2, "at least two rows of aliens (5)");
    check(f.game.blocks().size() > 200, "four bunkers made of blocks");
    check(f.game.lives() == 3 && f.game.score() == 0 && f.game.state() == State::Playing, "3 lives, score 0");
    check(f.game.aliens().capacity() == kAlienCount && f.game.aliens().chunkCount() == 1,
          "alien pool: designer-sized, reserved up front");
}

void formationMarchesAndDrops() {
    Fixture f;
    float startX = kViewWidth, startY = 0;
    f.game.aliens().forEach([&](const Alien& a) { startX = std::min(startX, a.x); startY = std::max(startY, a.y); });
    f.game.update(kSlowestStep + 0.001f);
    float x = kViewWidth;
    f.game.aliens().forEach([&](const Alien& a) { x = std::min(x, a.x); });
    check(x == startX + kStepX, "formation steps sideways");

    // Push the formation against the right edge: the next step drops and turns.
    f.game.aliensForTest().forEach([&](Alien& a) { a.x += 300; });
    f.game.update(kSlowestStep + 0.001f);
    float y = 0;
    f.game.aliens().forEach([&](const Alien& a) { y = std::max(y, a.y); });
    check(y == startY + kStepDown, "drops at the edge");
    x = kViewWidth;
    f.game.aliens().forEach([&](const Alien& a) { x = std::min(x, a.x); });
    const float afterDrop = x;
    f.game.update(kSlowestStep + 0.001f);
    x = kViewWidth;
    f.game.aliens().forEach([&](const Alien& a) { x = std::min(x, a.x); });
    check(x == afterDrop - kStepX, "then marches the other way");

    check(f.game.stepInterval() == kSlowestStep, "slow with a full formation");
    f.removeAllAliensBut(0);
    check(f.game.stepInterval() == kFastestStep, "fast with the last alien");
}

void shootingAliens() {
    Fixture f;
    check(f.game.fire(), "fire");
    check(!f.game.fire() && f.game.playerBullets() == 1, "one shot on screen at a time");
    Alien* target = nullptr;
    f.game.aliensForTest().forEach([&](Alien& a) { if (a.row == 0 && a.column == 0) target = &a; });
    f.putInPath(*target);
    f.game.update(kFrame);
    check(f.game.aliens().size() == kAlienCount - 1, "the hit alien is destroyed");
    check(f.game.score() == kRowPoints[0] && f.game.hiScore() == kRowPoints[0], "top row is worth 30");
    check(f.game.explosions().size() >= 1, "explosion");
    check(f.game.playerBullets() == 0 && f.game.fire(), "can fire again");
}

void alienFire() {
    Fixture f;
    int most = 0;
    bool any = false;
    for (int i = 0; i < 60 * 8; ++i) {
        f.game.update(kFrame);
        most = std::max(most, f.game.alienBullets());
        any = any || f.game.alienBullets() > 0;
    }
    check(any, "aliens shoot");
    check(most <= kMaxAlienBullets, "at most 3 alien shots at once");
}

void playerHits() {
    Fixture f;
    const Player& p = f.game.player();
    f.game.spawnAlienBulletForTest(p.x + kPlayerWidth * 0.5f, kPlayerY - 20);
    f.run(0.2f);
    check(f.game.lives() == 2 && p.grace > 0, "hit: one life lost, short grace");
    f.game.spawnAlienBulletForTest(p.x + kPlayerWidth * 0.5f, kPlayerY - 20);
    f.run(0.2f);
    check(f.game.lives() == 2, "no second loss during the grace period");
    f.run(kRespawnGrace);
    f.game.setLivesForTest(1);
    f.game.spawnAlienBulletForTest(f.game.player().x + kPlayerWidth * 0.5f, kPlayerY - 20);
    f.run(0.2f);
    check(f.game.lives() == 0 && f.game.state() == State::Lost, "last life: game over");
    check(!f.game.fire(), "no firing after game over");
    f.game.reset();
    check(f.game.state() == State::Playing && f.game.lives() == 3 && f.game.aliens().size() == kAlienCount,
          "R restarts the wave");
}

void bunkers() {
    Fixture f;
    const auto before = f.game.blocks().size();
    const float left = kViewWidth / (kBunkerCount + 1) - kBunkerColumns * kBlockSize * 0.5f;
    f.game.spawnAlienBulletForTest(left + kBlockSize * 5, kBunkerTop - 30);
    f.run(0.3f);
    check(f.game.blocks().size() == before - 1, "alien shot chips one block");
}

void winning() {
    Fixture f;
    f.removeAllAliensBut(20);
    check(f.game.fire(), "fire at the last alien");
    Alien* last = nullptr;
    f.game.aliensForTest().forEach([&](Alien& a) { last = &a; });
    f.putInPath(*last);
    f.game.update(kFrame);
    check(f.game.aliens().size() == 0 && f.game.state() == State::Won, "all aliens gone: you win");
}

void invasion() {
    Fixture f;
    f.game.aliensForTest().forEach([&](Alien& a) { a.y = kInvasionY - kAlienHeight - 1; });
    f.run(kSlowestStep * 0.5f);
    check(f.game.state() == State::Playing, "just above the line: still playing");
    f.game.aliensForTest().forEach([&](Alien& a) { a.y += 1; });
    f.run(kSlowestStep + 0.05f);
    check(f.game.state() == State::Lost, "aliens reaching the player's line: game over");
}

void specialMoves() {
    Fixture f;
    const float x0 = f.game.player().x;
    check(f.game.dash(+1) && f.game.player().x == x0 + kDashDistance, "dash moves sideways");
    check(!f.game.dash(+1), "dash cooldown");
    f.run(kDashCooldown + 0.05f);
    check(f.game.dash(-1), "dash again after cooldown");

    check(f.game.fire() && f.game.spread() && f.game.playerBullets() == 4,
          "spread adds three shots even with one on screen");
    check(!f.game.spread(), "spread cooldown");

    check(f.game.shield() && f.game.shielded(), "shield on");
    const int lives = f.game.lives();
    f.game.spawnAlienBulletForTest(f.game.player().x + kPlayerWidth * 0.5f, kPlayerY - 30);
    f.run(0.3f);
    check(f.game.lives() == lives, "shield absorbs a hit");
    check(!f.game.shield(), "shield cooldown");
    f.run(kShieldTime);
    check(!f.game.shielded(), "shield wears off");
}

// The real bindings: keys -> InputPatternSystem -> InputEvents -> rules.
void controlsThroughThePatternSystem() {
    Fixture f;
    engine::input::InputPatternSystem patterns;
    bindControls(patterns);
    engine::event::InputEventSystem inputs(1);
    const auto deliver = [&] {
        for (const auto& m : patterns.takeMatches()) inputs.trigger(f.events, m.action);
        f.game.update(kFrame);
    };
    std::int64_t t = 0;

    // Space alone: a normal shot (on release, the spread chord can no longer happen).
    patterns.keyDown(SDL_SCANCODE_SPACE, t);
    patterns.keyUp(SDL_SCANCODE_SPACE, t += 60 * ms);
    deliver();
    check(f.game.playerBullets() == 1, "Space fires");
    f.game.reset();

    // A + D: shield (waits out the spread chord's window first).
    t += 1000 * ms;
    patterns.keyDown(SDL_SCANCODE_A, t);
    patterns.keyDown(SDL_SCANCODE_D, t + 30 * ms);
    deliver();
    check(!f.game.shielded(), "A + D: waiting in case Space follows");
    patterns.advance(t + 200 * ms);
    deliver();
    check(f.game.shielded() && f.game.playerBullets() == 0, "A + D: shield");
    patterns.keyUp(SDL_SCANCODE_A, t + 300 * ms);
    patterns.keyUp(SDL_SCANCODE_D, t + 300 * ms);
    f.game.reset();

    // A + D + Space in any order: spread only (no plain shot, no shield).
    t += 2000 * ms;
    patterns.keyDown(SDL_SCANCODE_SPACE, t);
    patterns.keyDown(SDL_SCANCODE_D, t + 20 * ms);
    patterns.keyDown(SDL_SCANCODE_A, t + 40 * ms);
    patterns.advance(t + 500 * ms);
    deliver();
    check(f.game.playerBullets() == 3 && !f.game.shielded(), "A + D + Space: spread shot only");
    for (auto k : {SDL_SCANCODE_SPACE, SDL_SCANCODE_D, SDL_SCANCODE_A}) patterns.keyUp(k, t + 600 * ms);
    f.game.reset();

    // D, D: dash right.
    t += 3000 * ms;
    const float x0 = f.game.player().x;
    patterns.keyDown(SDL_SCANCODE_D, t);
    patterns.keyUp(SDL_SCANCODE_D, t + 40 * ms);
    patterns.keyDown(SDL_SCANCODE_D, t + 120 * ms);
    deliver();
    check(f.game.player().x == x0 + kDashDistance, "D, D: dash right");
}

void poolsUnderLoad() {
    Fixture f;
    for (int i = 0; i < 40; ++i) f.game.spawnAlienBulletForTest(40.0f + i * 25.0f, 200.0f);
    const auto& s = f.game.bullets().stats();
    check(f.game.bullets().size() == 40 && s.chunks >= 3 && s.failedAllocations == 0,
          "bullet pool grows in chunks under heavy fire");
    f.run(3.0f);
    check(f.game.explosions().stats().peak > 16 || f.game.explosions().chunkCount() >= 1,
          "explosions pooled");
}
} // namespace

int main() {
    startingWave();
    formationMarchesAndDrops();
    shootingAliens();
    alienFire();
    playerHits();
    bunkers();
    winning();
    invasion();
    specialMoves();
    controlsThroughThePatternSystem();
    poolsUnderLoad();
    if (failures) {
        std::cerr << failures << " invaders test(s) failed\n";
        return 1;
    }
    std::cout << "invaders tests passed\n";
    return 0;
}
