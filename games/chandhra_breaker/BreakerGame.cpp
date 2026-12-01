#include "BreakerGame.hpp"

#include "engine/Collision.hpp"
#include "engine/event/CoreEvents.hpp"

#include <algorithm>
#include <cmath>

namespace breaker {

using engine::memory::PoolOptions;

namespace {
constexpr std::int64_t kMs = 1000;   // the pattern system works in microseconds

// Scales (vx, vy) to `speed`, never letting the ball fly almost flat, which
// would make it crawl between the side walls.
void normalize(Ball& b, float speed) {
    float length = std::hypot(b.vx, b.vy);
    if (length < 1e-6f) { b.vx = 0; b.vy = -1; length = 1; }
    b.vx /= length;
    b.vy /= length;
    constexpr float kMinVertical = 0.25f;
    if (std::fabs(b.vy) < kMinVertical) {
        b.vy = b.vy < 0 ? -kMinVertical : kMinVertical;
        b.vx = (b.vx < 0 ? -1.0f : 1.0f) * std::sqrt(1.0f - kMinVertical * kMinVertical);
    }
    b.vx *= speed;
    b.vy *= speed;
}

float area(const SDL_FRect& r) { return r.w * r.h; }
} // namespace

void bindControls(engine::input::InputPatternSystem& patterns) {
    using engine::input::ChordPolicy;
    patterns.clearBindings();
    // Launch is the only single-key action; movement is held state (move_x).
    patterns.bindTap(SDL_SCANCODE_SPACE, kLaunch);
    for (const auto& [left, right] : {std::pair{SDL_SCANCODE_A, SDL_SCANCODE_D},
                                      std::pair{SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}}) {
        // Pressing both directions only stops the paddle, so it makes a natural chord.
        patterns.bindChord({{left, right}, kCatch, 120 * kMs, ChordPolicy::Overlay});
        patterns.bindSequence({{left, left}, kDashLeft, 250 * kMs});
        patterns.bindSequence({{right, right}, kDashRight, 250 * kMs});
    }
}

BreakerGame::BreakerGame(engine::event::EventManager& events, std::uint32_t seed)
    : events_(events),
      rng_(seed),
      bricks_(kBrickCount),
      balls_(2, PoolOptions::chunked(32, /*reclaimEmptyChunks*/ true, /*growBy*/ 2)),
      powerUps_(4, PoolOptions::chunked(64)),
      debris_(64, PoolOptions::chunked(2048, /*reclaimEmptyChunks*/ true)) {
    using engine::event::InputEvent;
    subscriptions_.push_back(events_.subscribe<InputEvent>([this](const InputEvent& e) { onInput(e); }));
    subscriptions_.push_back(events_.subscribe<BrickBroken>([this](const BrickBroken& e) { onBrickBroken(e); }));
    subscriptions_.push_back(events_.subscribe<BallLost>([this](const BallLost&) { onBallLost(); }));
    subscriptions_.push_back(events_.subscribe<PowerUpCaught>([this](const PowerUpCaught& e) { onPowerUpCaught(e); }));
    subscriptions_.push_back(events_.subscribe<WallCleared>([this](const WallCleared&) { finish(State::Won); }));
    reset();
}

BreakerGame::~BreakerGame() {
    for (const auto id : subscriptions_) events_.unsubscribe(id);
}

void BreakerGame::reset() {
    bricks_.clear();
    balls_.clear();
    powerUps_.clear();
    debris_.clear();
    paddle_ = Paddle{};
    state_ = State::Playing;
    score_ = 0;
    lives_ = kStartLives;
    baseSpeed_ = kBallStartSpeed;
    slowLeft_ = 0;
    buildWall();
    serveBall();
}

void BreakerGame::buildWall() {
    const float width = kBrickColumns * (kBrickWidth + kBrickGap) - kBrickGap;
    const float left = (kViewWidth - width) * 0.5f;
    for (int row = 0; row < kBrickRows; ++row) {
        for (int column = 0; column < kBrickColumns; ++column) {
            Brick* b = bricks_.create();
            b->row = row;
            b->column = column;
            b->x = left + column * (kBrickWidth + kBrickGap);
            b->y = kBricksTop + row * (kBrickHeight + kBrickGap);
            b->maxHits = b->hitsLeft = row < kToughRows ? 2 : 1;
        }
    }
}

Ball* BreakerGame::serveBall() {
    Ball* b = balls_.create();
    if (!b) return nullptr;
    b->stuck = true;
    b->stuckOffset = 0;   // centred on the paddle
    b->x = paddle_.centre - kBallSize * 0.5f;
    b->y = kPaddleY - kBallSize;
    b->vx = 0;
    b->vy = -1;
    return b;
}

float BreakerGame::pick(float low, float high) {
    return std::uniform_real_distribution<float>(low, high)(rng_);
}

float BreakerGame::speed() const { return baseSpeed_ * (slowLeft_ > 0 ? kSlowFactor : 1.0f); }

// ---- actions ----------------------------------------------------------------------

void BreakerGame::setMove(float direction) { paddle_.move = std::clamp(direction, -1.0f, 1.0f); }

bool BreakerGame::launch() {
    if (state_ != State::Playing) return false;
    bool any = false;
    balls_.forEach([&](Ball& b) {
        if (!b.stuck) return;
        // Same rule as a bounce: the further from the centre, the steeper.
        const float offset = std::clamp(b.stuckOffset / (paddle_.width() * 0.5f), -1.0f, 1.0f);
        const float angle = offset * kMaxBounceAngle;
        b.stuck = false;
        b.vx = std::sin(angle);
        b.vy = -std::cos(angle);
        normalize(b, speed());
        any = true;
    });
    return any;
}

bool BreakerGame::armCatch() {
    if (state_ != State::Playing || paddle_.catchCooldown > 0) return false;
    paddle_.catchLeft = kCatchTime;
    paddle_.catchCooldown = kCatchCooldown;
    return true;
}

bool BreakerGame::dash(int direction) {
    if (state_ != State::Playing || paddle_.dashCooldown > 0 || direction == 0) return false;
    const float half = paddle_.width() * 0.5f;
    paddle_.dashFromCentre = paddle_.centre;
    paddle_.centre = std::clamp(paddle_.centre + (direction > 0 ? kDashDistance : -kDashDistance), half,
                                kViewWidth - half);
    paddle_.dashTrail = 0.18f;
    paddle_.dashCooldown = kDashCooldown;
    return true;
}

void BreakerGame::onInput(const engine::event::InputEvent& e) {
    if (e.action == kMoveX) setMove(e.value);
    else if (e.action == kLaunch) launch();
    else if (e.action == kCatch) armCatch();
    else if (e.action == kDashLeft) dash(-1);
    else if (e.action == kDashRight) dash(+1);
}

// ---- simulation ---------------------------------------------------------------------

void BreakerGame::update(float dt) {
    debris_.forEach([&](Debris& d) {   // keeps falling in every state
        d.vy += kDebrisGravity * dt;
        d.x += d.vx * dt;
        d.y += d.vy * dt;
        d.age += dt;
        if (d.age >= kDebrisLife) debris_.destroy(&d);
    });
    if (state_ == State::Playing && dt > 0) {
        Paddle& p = paddle_;
        for (float* timer : {&p.growLeft, &p.catchLeft, &p.catchCooldown, &p.dashCooldown, &p.dashTrail, &slowLeft_}) {
            *timer = std::max(0.0f, *timer - dt);
        }
        const float half = p.width() * 0.5f;
        p.centre = std::clamp(p.centre + p.move * kPaddleSpeed * dt, half, kViewWidth - half);

        balls_.forEach([&](Ball& b) {
            moveBall(b, dt);
            if (b.y > kViewHeight) balls_.destroy(&b);   // fell past the paddle
        });
        if (balls_.size() == 0) events_.raise(BallLost{});
        updatePowerUps(dt);
    }
    events_.dispatchDue();   // bricks, power-ups, lost balls: handled this frame
}

void BreakerGame::moveBall(Ball& b, float dt) {
    if (b.stuck) {   // rides on the paddle until launched
        b.x = paddle_.centre + b.stuckOffset - kBallSize * 0.5f;
        b.y = kPaddleY - kBallSize;
        return;
    }
    const float s = speed();
    normalize(b, s);
    // Small sub-steps, so a fast ball cannot skip through a brick in one frame.
    const int steps = std::max(1, static_cast<int>(std::ceil(s * dt / kMaxStep)));
    const float h = dt / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) {
        b.x += b.vx * h;
        b.y += b.vy * h;

        // Walls and ceiling: reflect.
        if (b.x < 0) { b.x = 0; b.vx = std::fabs(b.vx); }
        if (b.x + kBallSize > kViewWidth) { b.x = kViewWidth - kBallSize; b.vx = -std::fabs(b.vx); }
        if (b.y < kPlayTop) { b.y = kPlayTop; b.vy = std::fabs(b.vy); }

        // Paddle: the landing point sets the new angle (or the ball is caught).
        if (b.vy > 0 && engine::Collision::overlaps(b.box(), paddle_.box())) {
            if (bouncePaddle(b)) return;   // caught
            normalize(b, s);
            continue;
        }

        // Bricks: the most overlapped one decides the bounce.
        const SDL_FRect box = b.box();
        Brick* hit = nullptr;
        float most = 0;
        bricks_.forEach([&](Brick& brick) {
            const auto m = engine::Collision::manifold(box, brick.box());
            if (m.colliding && area(m.intersection) > most) {
                most = area(m.intersection);
                hit = &brick;
            }
        });
        if (hit) {
            // Collision response: push the ball out along the normal, then
            // reflect the velocity component that points into the brick.
            const auto m = engine::Collision::manifold(box, hit->box());
            b.x += m.normal.x * m.depth;
            b.y += m.normal.y * m.depth;
            if (std::fabs(m.normal.x) > std::fabs(m.normal.y)) {
                b.vx = m.normal.x > 0 ? std::fabs(b.vx) : -std::fabs(b.vx);
            } else {
                b.vy = m.normal.y > 0 ? std::fabs(b.vy) : -std::fabs(b.vy);
            }
            hitBrick(*hit);
        }
        if (b.y > kViewHeight) return;   // fell; the caller removes it
    }
}

bool BreakerGame::bouncePaddle(Ball& b) {
    b.y = kPaddleY - kBallSize;
    const float centreX = b.x + kBallSize * 0.5f;
    if (paddle_.catchLeft > 0) {   // A + D: stick, Space relaunches
        b.stuck = true;
        b.stuckOffset = std::clamp(centreX - paddle_.centre, -paddle_.width() * 0.5f, paddle_.width() * 0.5f);
        paddle_.catchLeft = 0;
        return true;
    }
    const float offset = std::clamp((centreX - paddle_.centre) / (paddle_.width() * 0.5f), -1.0f, 1.0f);
    const float angle = offset * kMaxBounceAngle;   // centre: straight up; edges: 60 degrees
    b.vx = std::sin(angle);
    b.vy = -std::cos(angle);
    return false;
}

void BreakerGame::hitBrick(Brick& brick) {
    if (--brick.hitsLeft > 0) {   // a tough brick cracks
        spray(brick.x + kBrickWidth * 0.5f, brick.y + kBrickHeight * 0.5f, kRowColor[brick.row], 3);
        return;
    }
    const BrickBroken e{brick.row, kRowPoints[brick.row], brick.x + kBrickWidth * 0.5f,
                        brick.y + kBrickHeight * 0.5f, kRowColor[brick.row]};
    bricks_.destroy(&brick);
    events_.raise(e);
}

void BreakerGame::updatePowerUps(float dt) {
    const SDL_FRect pad = paddle_.box();
    powerUps_.forEach([&](PowerUp& p) {
        p.y += kPowerUpFallSpeed * dt;
        if (engine::Collision::overlaps(p.box(), pad)) {
            events_.raise(PowerUpCaught{p.kind});
            powerUps_.destroy(&p);
        } else if (p.y > kViewHeight) {
            powerUps_.destroy(&p);
        }
    });
}

PowerUp* BreakerGame::spawnPowerUpForTest(PowerUpKind kind, float x, float y) {
    PowerUp* p = powerUps_.create();
    if (!p) return nullptr;
    p->kind = kind;
    p->x = x;
    p->y = y;
    return p;
}

void BreakerGame::spray(float x, float y, SDL_Color color, int count) {
    for (int i = 0; i < count; ++i) {
        Debris* d = debris_.create();
        if (!d) return;
        d->x = x;
        d->y = y;
        d->vx = pick(-220.0f, 220.0f);
        d->vy = pick(-320.0f, -60.0f);
        d->age = 0;
        d->color = color;
    }
}

// ---- event handlers -------------------------------------------------------------

void BreakerGame::onBrickBroken(const BrickBroken& e) {
    score_ += e.points;
    hiScore_ = std::max(hiScore_, score_);
    spray(e.x, e.y, e.color, 10);
    baseSpeed_ = std::min(kBallMaxSpeed, baseSpeed_ + kSpeedUpPerBrick);
    if (pick(0.0f, 1.0f) < kPowerUpChance) {
        const auto kind = static_cast<PowerUpKind>(std::uniform_int_distribution<int>(0, 2)(rng_));
        spawnPowerUpForTest(kind, e.x - kPowerUpWidth * 0.5f, e.y);
    }
    if (bricks_.size() == 0) events_.raise(WallCleared{});
}

void BreakerGame::onBallLost() {
    if (state_ != State::Playing || balls_.size() > 0) return;
    lives_ = std::max(0, lives_ - 1);
    // Power-ups end with the ball, as in the classic game.
    paddle_.growLeft = 0;
    slowLeft_ = 0;
    powerUps_.clear();
    if (lives_ == 0) finish(State::Lost);
    else serveBall();
}

void BreakerGame::onPowerUpCaught(const PowerUpCaught& e) {
    if (state_ != State::Playing) return;
    switch (e.kind) {
    case PowerUpKind::Grow:
        paddle_.growLeft = kGrowTime;
        break;
    case PowerUpKind::Slow:
        slowLeft_ = kSlowTime;
        break;
    case PowerUpKind::Multi: {
        // Split a moving ball into three (launch a resting one first).
        Ball* source = nullptr;
        balls_.forEach([&](Ball& b) { if (!source && !b.stuck) source = &b; });
        if (!source) {
            launch();
            balls_.forEach([&](Ball& b) { if (!source) source = &b; });
        }
        if (!source) break;
        const Ball copy = *source;
        for (const float angle : {-kMultiSpread, kMultiSpread}) {
            Ball* b = balls_.create();
            if (!b) break;
            *b = copy;
            b->vx = copy.vx * std::cos(angle) - copy.vy * std::sin(angle);
            b->vy = copy.vx * std::sin(angle) + copy.vy * std::cos(angle);
            normalize(*b, speed());
        }
        break;
    }
    }
}

void BreakerGame::finish(State state) {
    if (state_ != State::Playing) return;
    state_ = state;
    hiScore_ = std::max(hiScore_, score_);
    paddle_.move = 0;
}

} // namespace breaker
