// Brick Breaker rules (Milestone 5, Section 4). No window.
#include "BreakerGame.hpp"

#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/input/InputPatterns.hpp"
#include "engine/time/Clock.hpp"
#include "engine/time/Timeline.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace breaker;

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
    BreakerGame game{events, 3};

    void run(float seconds) {
        for (float t = 0; t < seconds; t += kFrame) game.update(kFrame);
    }
    Ball& ball() {
        Ball* found = nullptr;
        game.ballsForTest().forEach([&](Ball& b) { if (!found) found = &b; });
        return *found;
    }
    // Puts the ball somewhere, flying in a direction (not resting on the paddle).
    Ball& aim(float x, float y, float vx, float vy) {
        Ball& b = ball();
        b.stuck = false;
        b.x = x;
        b.y = y;
        b.vx = vx;
        b.vy = vy;
        return b;
    }
    Brick* brick(int row, int column) {
        Brick* found = nullptr;
        game.bricksForTest().forEach([&](Brick& b) { if (b.row == row && b.column == column) found = &b; });
        return found;
    }
    float speedOf(const Ball& b) const { return std::hypot(b.vx, b.vy); }
};

void startingWall() {
    Fixture f;
    check(f.game.bricks().size() == kBrickCount, "8 x 14 bricks");
    check(f.brick(0, 0)->maxHits == 2 && f.brick(kBrickRows - 1, 0)->maxHits == 1, "top rows are tough");
    check(f.game.balls().size() == 1 && f.ball().stuck, "one ball resting on the paddle");
    check(f.game.lives() == 3 && f.game.score() == 0, "3 lives, score 0");
    check(f.game.bricks().capacity() == kBrickCount && f.game.bricks().chunkCount() == 1,
          "brick pool: designer-sized, reserved up front");
    const float x0 = f.ball().x;
    f.game.setMove(1);
    f.run(0.2f);
    check(f.ball().x > x0 && f.ball().stuck, "the resting ball rides with the paddle");
}

void launching() {
    Fixture f;
    check(f.game.launch(), "launch");
    check(!f.game.launch(), "nothing left to launch");
    f.game.update(kFrame);
    check(f.ball().vy < 0 && f.ball().y < kPaddleY - kBallSize, "the ball flies up");
}

void walls() {
    Fixture f;
    Ball& b = f.aim(3, 400, -1, -0.5f);
    f.game.update(kFrame);
    check(b.vx > 0, "left wall reflects");
    f.aim(kViewWidth - kBallSize - 3, 400, 1, -0.5f);
    f.game.update(kFrame);
    check(f.ball().vx < 0, "right wall reflects");
    f.aim(10, kPlayTop + 2, 0.3f, -1);   // left margin: no bricks there
    f.game.update(kFrame);
    check(f.ball().vy > 0, "ceiling reflects");
}

void brickBounces() {
    Fixture f;
    // From below: the bottom row, straight up.
    Brick* low = f.brick(kBrickRows - 1, 5);
    const float x = low->x + kBrickWidth * 0.5f - kBallSize * 0.5f, below = low->y + kBrickHeight + 2;
    f.aim(x, below, 0, -1);
    f.game.update(kFrame);
    check(f.ball().vy > 0, "hit from below: bounces down");
    check(f.brick(kBrickRows - 1, 5) == nullptr && f.game.score() == kRowPoints[kBrickRows - 1],
          "the brick breaks and scores");

    // From the side: the left end of the bottom row.
    Brick* end = f.brick(kBrickRows - 1, 0);
    f.aim(end->x - kBallSize - 1, end->y + 4, 1, -0.3f);
    f.game.update(kFrame);
    check(f.ball().vx < 0, "hit on the side: bounces back sideways");
    check(f.brick(kBrickRows - 1, 0) == nullptr, "side hit breaks it too");

    // A tough brick needs two hits (moved into the open to hit it twice).
    Brick* tough = f.brick(0, 3);
    tough->x = 600;
    tough->y = 480;
    const int score = f.game.score();
    f.aim(600 + kBrickWidth * 0.5f, 480 + kBrickHeight + 2, 0, -1);
    f.game.update(kFrame);
    check(f.brick(0, 3) && f.brick(0, 3)->hitsLeft == 1 && f.game.score() == score, "first hit only cracks it");
    f.aim(600 + kBrickWidth * 0.5f, 480 + kBrickHeight + 2, 0, -1);
    f.game.update(kFrame);
    check(!f.brick(0, 3) && f.game.score() == score + kRowPoints[0], "second hit breaks it");
}

void paddleAngles() {
    Fixture f;
    const Paddle& p = f.game.paddle();
    f.aim(p.centre - kBallSize * 0.5f, kPaddleY - kBallSize - 3, 0, 1);
    f.game.update(kFrame);
    check(f.ball().vy < 0 && std::fabs(f.ball().vx) < 1.0f, "centre of the paddle: straight up");
    f.aim(p.centre + p.width() * 0.5f - kBallSize * 0.5f - 1, kPaddleY - kBallSize - 3, 0, 1);
    f.game.update(kFrame);
    check(f.ball().vy < 0 && f.ball().vx > 0.75f * f.speedOf(f.ball()), "right edge: steep to the right");
    f.aim(p.centre - p.width() * 0.5f - kBallSize * 0.5f + 1, kPaddleY - kBallSize - 3, 0, 1);
    f.game.update(kFrame);
    check(f.ball().vx < -0.75f * f.speedOf(f.ball()), "left edge: steep to the left");
}

void physicsIsStable() {
    Fixture f;
    f.game.launch();
    int bounces = 0;
    float lastVy = -1;
    for (int i = 0; i < 60 * 6; ++i) {   // six seconds of bouncing
        f.game.setMove(0);
        const float expected = f.game.speed();   // a broken brick speeds up the NEXT frame
        f.game.update(kFrame);
        if (f.game.balls().size() == 0 || f.ball().stuck) break;
        if ((f.ball().vy > 0) != (lastVy > 0)) ++bounces;
        lastVy = f.ball().vy;
        if (std::fabs(f.speedOf(f.ball()) - expected) > 0.5f) {
            check(false, "ball speed stays constant between speed-ups");
            break;
        }
    }
    check(bounces >= 2, "the ball actually bounced during the run");
    // A long frame (0.1 s) moves the ball 43 px: the sub-steps still find the brick.
    Fixture g;
    Brick* low = g.brick(kBrickRows - 1, 7);
    g.aim(low->x + 30, low->y + kBrickHeight + 30, 0, -1);
    g.game.update(0.1f);
    check(g.brick(kBrickRows - 1, 7) == nullptr, "no tunnelling through a brick on a long frame");
}

void losingBalls() {
    Fixture f;
    f.aim(40, 700, 0.3f, 1);   // far from the paddle, falling
    f.run(0.2f);
    check(f.game.lives() == 2 && f.game.balls().size() == 1 && f.ball().stuck, "lost ball: one life, a new ball");
    f.game.setLivesForTest(1);
    f.aim(40, 700, 0.3f, 1);
    f.run(0.2f);
    check(f.game.state() == State::Lost && f.game.lives() == 0, "last ball, last life: game over");
    f.game.reset();
    check(f.game.state() == State::Playing && f.game.bricks().size() == kBrickCount, "R restarts");
}

void powerUps() {
    Fixture f;
    const float centre = f.game.paddle().centre;
    f.game.spawnPowerUpForTest(PowerUpKind::Grow, centre - kPowerUpWidth * 0.5f, kPaddleY - 10);
    f.game.update(kFrame);
    check(f.game.paddle().width() == kPaddleWidth * kGrowFactor, "G: wider paddle");
    f.run(kGrowTime + 0.1f);
    check(f.game.paddle().width() == kPaddleWidth, "G wears off");

    const float normal = f.game.speed();
    f.game.spawnPowerUpForTest(PowerUpKind::Slow, f.game.paddle().centre - kPowerUpWidth * 0.5f, kPaddleY - 10);
    f.game.update(kFrame);
    check(std::fabs(f.game.speed() - normal * kSlowFactor) < 0.01f, "S: slower ball");

    f.game.launch();
    f.game.update(kFrame);
    f.game.spawnPowerUpForTest(PowerUpKind::Multi, f.game.paddle().centre - kPowerUpWidth * 0.5f, kPaddleY - 10);
    f.game.update(kFrame);
    check(f.game.balls().size() == 3, "M: three balls");
    check(f.game.balls().chunkCount() >= 2 && f.game.balls().stats().failedAllocations == 0,
          "the ball pool grew a chunk for multi-ball");
    // Losing one of several balls costs no life.
    int dropped = 0;
    f.game.ballsForTest().forEach([&](Ball& b) {
        if (dropped++ == 0) { b.x = 30; b.y = 710; b.vx = 0.2f; b.vy = 1; }
    });
    f.run(0.1f);
    check(f.game.lives() == 3 && f.game.balls().size() == 2, "one of three balls lost: no life lost");

    Fixture g;   // a missed power-up falls away
    g.game.spawnPowerUpForTest(PowerUpKind::Grow, 20, 600);
    g.run(1.0f);
    check(g.game.powerUps().size() == 0 && g.game.paddle().width() == kPaddleWidth, "missed power-up is gone");

    Fixture h;   // power-ups drop from broken bricks now and then
    for (int i = 0; i < 40; ++i) h.events.raise(BrickBroken{7, 10, 600, 300, SDL_Color{255, 255, 255, 255}});
    h.game.update(0);
    check(h.game.powerUps().size() > 0, "some broken bricks drop a power-up");
}

void winning() {
    Fixture f;
    Brick* last = f.brick(kBrickRows - 1, 4);
    f.game.bricksForTest().forEach([&](Brick& b) { if (&b != last) f.game.bricksForTest().destroy(&b); });
    f.aim(last->x + 30, last->y + kBrickHeight + 2, 0, -1);
    f.game.update(kFrame);
    check(f.game.bricks().size() == 0 && f.game.state() == State::Won, "last brick: you win");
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

    // A + D: catch. The next ball that lands sticks; Space relaunches it.
    patterns.keyDown(SDL_SCANCODE_A, t);
    patterns.keyDown(SDL_SCANCODE_D, t + 30 * ms);
    deliver();
    check(f.game.paddle().catchLeft > 0, "A + D: catch armed");
    patterns.keyUp(SDL_SCANCODE_A, t + 100 * ms);
    patterns.keyUp(SDL_SCANCODE_D, t + 100 * ms);
    const Paddle& p = f.game.paddle();
    f.aim(p.centre + 20, kPaddleY - kBallSize - 3, 0, 1);
    f.game.update(kFrame);
    check(f.ball().stuck && f.game.paddle().catchLeft == 0, "the ball is caught");
    patterns.keyDown(SDL_SCANCODE_SPACE, t += 1000 * ms);
    deliver();
    patterns.keyUp(SDL_SCANCODE_SPACE, t + 50 * ms);
    check(!f.ball().stuck && f.ball().vy < 0 && f.ball().vx > 0, "Space relaunches it (angled by where it sat)");

    // D, D: dash right.
    t += 2000 * ms;
    const float c0 = f.game.paddle().centre;
    patterns.keyDown(SDL_SCANCODE_D, t);
    patterns.keyUp(SDL_SCANCODE_D, t + 40 * ms);
    patterns.keyDown(SDL_SCANCODE_D, t + 120 * ms);
    deliver();
    check(f.game.paddle().centre == std::min(c0 + kDashDistance, kViewWidth - kPaddleWidth * 0.5f), "D, D: dash right");
}
} // namespace

int main() {
    startingWall();
    launching();
    walls();
    brickBounces();
    paddleAngles();
    physicsIsStable();
    losingBalls();
    powerUps();
    winning();
    controlsThroughThePatternSystem();
    if (failures) {
        std::cerr << failures << " breaker test(s) failed\n";
        return 1;
    }
    std::cout << "breaker tests passed\n";
    return 0;
}
