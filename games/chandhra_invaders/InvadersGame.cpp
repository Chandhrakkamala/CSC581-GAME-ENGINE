#include "InvadersGame.hpp"

#include "engine/Collision.hpp"
#include "engine/event/CoreEvents.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace invaders {

using engine::memory::PoolOptions;

namespace {
constexpr std::int64_t kMs = 1000;   // the pattern system works in microseconds

// Bunker shape: a 12 x 8 block with rounded top corners and an arch underneath.
bool bunkerCell(int row, int column) {
    if (row == 0 && (column < 2 || column > kBunkerColumns - 3)) return false;
    if (row == 1 && (column == 0 || column == kBunkerColumns - 1)) return false;
    if (row == 4 && (column == 5 || column == 6)) return false;
    if (row >= 5 && column >= 4 && column <= 7) return false;
    return true;
}

template<class T>
bool contains(const std::vector<T*>& list, const T* item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

float centreX(const SDL_FRect& r) { return r.x + r.w * 0.5f; }
float centreY(const SDL_FRect& r) { return r.y + r.h * 0.5f; }
} // namespace

void bindControls(engine::input::InputPatternSystem& patterns) {
    using engine::input::ChordPolicy;
    patterns.clearBindings();
    // Fire is the only single-key action; movement is held state (move_x).
    patterns.bindTap(SDL_SCANCODE_SPACE, kFire);
    for (const auto& [left, right] : {std::pair{SDL_SCANCODE_A, SDL_SCANCODE_D},
                                     std::pair{SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}}) {
        // Defer: a Space press waits up to 120 ms (or until released) in case it
        // becomes the spread chord, so a spread never also fires a normal shot.
        patterns.bindChord({{left, right, SDL_SCANCODE_SPACE}, kSpread, 120 * kMs, ChordPolicy::Defer});
        // Pressing both directions only stops the cat, so it makes a natural chord.
        patterns.bindChord({{left, right}, kShield, 120 * kMs, ChordPolicy::Overlay});
        patterns.bindSequence({{left, left}, kDashLeft, 250 * kMs});
        patterns.bindSequence({{right, right}, kDashRight, 250 * kMs});
    }
}

InvadersGame::InvadersGame(engine::event::EventManager& events, std::uint32_t seed)
    : events_(events),
      rng_(seed),
      aliens_(kAlienCount),
      bullets_(16, PoolOptions::chunked(256)),
      blocks_(kBunkerCount * kBunkerColumns * kBunkerRows),
      explosions_(16, PoolOptions::chunked(512, /*reclaimEmptyChunks*/ true)) {
    using engine::event::InputEvent;
    subscriptions_.push_back(events_.subscribe<InputEvent>([this](const InputEvent& e) { onInput(e); }));
    subscriptions_.push_back(events_.subscribe<AlienDestroyed>([this](const AlienDestroyed& e) { onAlienDestroyed(e); }));
    subscriptions_.push_back(events_.subscribe<PlayerHit>([this](const PlayerHit& e) { onPlayerHit(e); }));
    subscriptions_.push_back(events_.subscribe<WaveCleared>([this](const WaveCleared&) { finish(State::Won); }));
    subscriptions_.push_back(events_.subscribe<Invaded>([this](const Invaded&) { finish(State::Lost); }));
    reset();
}

InvadersGame::~InvadersGame() {
    for (const auto id : subscriptions_) events_.unsubscribe(id);
}

void InvadersGame::reset() {
    aliens_.clear();
    bullets_.clear();
    blocks_.clear();
    explosions_.clear();
    player_ = Player{};
    state_ = State::Playing;
    score_ = 0;
    lives_ = kStartLives;
    direction_ = 1;
    stepTimer_ = 0;
    formationFrame_ = 0;
    buildFormation();
    buildBunkers();
    resetFireTimer();
}

void InvadersGame::buildFormation() {
    const float width = (kAlienColumns - 1) * kCellWidth + kAlienWidth;
    const float left = (kViewWidth - width) * 0.5f;
    for (int row = 0; row < kAlienRows; ++row) {
        for (int column = 0; column < kAlienColumns; ++column) {
            Alien* alien = aliens_.create();
            alien->row = row;
            alien->column = column;
            alien->x = left + column * kCellWidth;
            alien->y = kFormationTop + row * kCellHeight;
        }
    }
}

void InvadersGame::buildBunkers() {
    const float width = kBunkerColumns * kBlockSize;
    for (int b = 0; b < kBunkerCount; ++b) {
        const float left = kViewWidth * static_cast<float>(b + 1) / (kBunkerCount + 1) - width * 0.5f;
        for (int row = 0; row < kBunkerRows; ++row) {
            for (int column = 0; column < kBunkerColumns; ++column) {
                if (!bunkerCell(row, column)) continue;
                BunkerBlock* block = blocks_.create();
                block->x = left + column * kBlockSize;
                block->y = kBunkerTop + row * kBlockSize;
            }
        }
    }
}

// ---- actions ----------------------------------------------------------------------

void InvadersGame::setMove(float direction) {
    player_.move = std::clamp(direction, -1.0f, 1.0f);
    if (player_.move != 0) player_.facingLeft = player_.move < 0;
}

bool InvadersGame::fire() {
    if (state_ != State::Playing || playerBullets() > 0) return false;   // one shot on screen
    Bullet* b = bullets_.create();
    if (!b) return false;
    b->owner = Owner::Player;
    b->x = player_.x + (kPlayerWidth - kBulletWidth) * 0.5f;
    b->y = kPlayerY - kBulletHeight;
    b->vx = 0;
    b->vy = -kPlayerBulletSpeed;
    return true;
}

bool InvadersGame::spread() {
    if (state_ != State::Playing || player_.spreadCooldown > 0) return false;
    for (const float angle : {-kSpreadAngle, 0.0f, kSpreadAngle}) {
        Bullet* b = bullets_.create();
        if (!b) break;
        b->owner = Owner::Player;
        b->x = player_.x + (kPlayerWidth - kBulletWidth) * 0.5f;
        b->y = kPlayerY - kBulletHeight;
        b->vx = std::sin(angle) * kPlayerBulletSpeed;
        b->vy = -std::cos(angle) * kPlayerBulletSpeed;
    }
    player_.spreadCooldown = kSpreadCooldown;
    return true;
}

bool InvadersGame::shield() {
    if (state_ != State::Playing || player_.shieldCooldown > 0) return false;
    player_.shieldLeft = kShieldTime;
    player_.shieldCooldown = kShieldCooldown;
    return true;
}

bool InvadersGame::dash(int direction) {
    if (state_ != State::Playing || player_.dashCooldown > 0 || direction == 0) return false;
    player_.dashFromX = player_.x;
    player_.x = std::clamp(player_.x + (direction > 0 ? kDashDistance : -kDashDistance), kEdgeMargin,
                           kViewWidth - kPlayerWidth - kEdgeMargin);
    player_.facingLeft = direction < 0;
    player_.dashTrail = 0.18f;
    player_.dashCooldown = kDashCooldown;
    return true;
}

void InvadersGame::onInput(const engine::event::InputEvent& e) {
    if (e.action == kMoveX) setMove(e.value);
    else if (e.action == kFire) fire();
    else if (e.action == kSpread) spread();
    else if (e.action == kShield) shield();
    else if (e.action == kDashLeft) dash(-1);
    else if (e.action == kDashRight) dash(+1);
}

// ---- simulation ---------------------------------------------------------------------

float InvadersGame::stepInterval() const {
    const auto alive = static_cast<float>(aliens_.size());
    if (alive <= 1) return kFastestStep;
    const float t = (alive - 1) / static_cast<float>(kAlienCount - 1);
    return kFastestStep + (kSlowestStep - kFastestStep) * t;
}

void InvadersGame::update(float dt) {
    // Explosions keep fading in every state.
    explosions_.forEach([&](Explosion& e) {
        e.age += dt;
        if (e.age >= kExplosionTime) explosions_.destroy(&e);
    });
    if (state_ == State::Playing && dt > 0) {
        Player& p = player_;
        p.x = std::clamp(p.x + p.move * kPlayerSpeed * dt, kEdgeMargin, kViewWidth - kPlayerWidth - kEdgeMargin);
        for (float* timer : {&p.shieldLeft, &p.shieldCooldown, &p.dashCooldown, &p.spreadCooldown, &p.grace,
                             &p.dashTrail}) {
            *timer = std::max(0.0f, *timer - dt);
        }

        stepTimer_ += dt;
        for (int steps = 0; steps < 4 && stepTimer_ >= stepInterval(); ++steps) {
            stepTimer_ -= stepInterval();
            stepFormation();
        }
        alienFire(dt);
        moveBullets(dt);
        collide();
    }
    events_.dispatchDue();   // kills, hits, end of wave: handled this frame
}

void InvadersGame::stepFormation() {
    if (aliens_.size() == 0) return;
    float minX = kViewWidth, maxX = 0;
    aliens_.forEach([&](const Alien& a) {
        minX = std::min(minX, a.x);
        maxX = std::max(maxX, a.x + kAlienWidth);
    });
    const bool hitEdge = direction_ > 0 ? maxX + kStepX > kViewWidth - kEdgeMargin : minX - kStepX < kEdgeMargin;
    bool invaded = false;
    aliens_.forEach([&](Alien& a) {
        if (hitEdge) a.y += kStepDown;
        else a.x += direction_ * kStepX;
        if (a.y + kAlienHeight >= kInvasionY) invaded = true;
    });
    if (hitEdge) direction_ = -direction_;
    ++formationFrame_;
    // Marching aliens crush the bunker blocks they walk into.
    deadBlocks_.clear();
    aliens_.forEach([&](const Alien& a) {
        const SDL_FRect box = a.box();
        blocks_.forEach([&](BunkerBlock& b) {
            if (engine::Collision::overlaps(box, b.box())) deadBlocks_.push_back(&b);
        });
    });
    for (BunkerBlock* b : deadBlocks_) if (blocks_.isLive(b)) blocks_.destroy(b);
    if (invaded) events_.raise(Invaded{});
}

void InvadersGame::resetFireTimer() {
    std::uniform_real_distribution<float> wait(kAlienFireMin, kAlienFireMax);
    fireTimer_ = wait(rng_);
}

void InvadersGame::alienFire(float dt) {
    fireTimer_ -= dt;
    if (fireTimer_ > 0) return;
    resetFireTimer();
    if (alienBullets() >= kMaxAlienBullets || aliens_.size() == 0) return;
    // Only the lowest alien of a column may shoot (they never shoot each other).
    std::array<const Alien*, kAlienColumns> lowest{};
    aliens_.forEach([&](const Alien& a) {
        if (!lowest[a.column] || a.y > lowest[a.column]->y) lowest[a.column] = &a;
    });
    std::vector<const Alien*> shooters;
    for (const Alien* a : lowest) if (a) shooters.push_back(a);
    std::uniform_int_distribution<std::size_t> pick(0, shooters.size() - 1);
    const Alien* shooter = shooters[pick(rng_)];
    spawnAlienBulletForTest(shooter->x + (kAlienWidth - kBulletWidth) * 0.5f, shooter->y + kAlienHeight);
}

Bullet* InvadersGame::spawnAlienBulletForTest(float x, float y) {
    Bullet* b = bullets_.create();
    if (!b) return nullptr;
    b->owner = Owner::Alien;
    b->x = x;
    b->y = y;
    b->vx = 0;
    b->vy = kAlienBulletSpeed;
    return b;
}

void InvadersGame::moveBullets(float dt) {
    bullets_.forEach([&](Bullet& b) {
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        if (b.owner == Owner::Alien && b.y + kBulletHeight >= kGroundY) {
            explode(b.x + kBulletWidth * 0.5f, kGroundY - 4, SDL_Color{230, 40, 40, 255}, 18);   // splash
            bullets_.destroy(&b);
        } else if (b.y + kBulletHeight < kHudHeight || b.x < -kBulletWidth || b.x > kViewWidth) {
            bullets_.destroy(&b);
        }
    });
}

void InvadersGame::collide() {
    deadBullets_.clear();
    bullets_.forEach([&](Bullet& b) {
        if (contains(deadBullets_, &b)) return;   // already hit by another bullet this frame
        const SDL_FRect box = b.box();
        BunkerBlock* block = nullptr;
        blocks_.forEach([&](BunkerBlock& k) { if (!block && engine::Collision::overlaps(box, k.box())) block = &k; });

        if (b.owner == Owner::Player) {
            Alien* alien = nullptr;
            aliens_.forEach([&](Alien& a) { if (!alien && engine::Collision::overlaps(box, a.box())) alien = &a; });
            if (alien) {
                const SDL_FRect a = alien->box();
                events_.raise(AlienDestroyed{alien->row, alien->column, kRowPoints[alien->row], centreX(a), centreY(a)});
                aliens_.destroy(alien);
                deadBullets_.push_back(&b);
                return;
            }
            if (block) {
                blocks_.destroy(block);
                deadBullets_.push_back(&b);
                return;
            }
            // Shots that meet in the air cancel out.
            Bullet* other = nullptr;
            bullets_.forEach([&](Bullet& o) {
                if (!other && o.owner == Owner::Alien && !contains(deadBullets_, &o) && engine::Collision::overlaps(box, o.box()))
                    other = &o;
            });
            if (other) {
                explode(centreX(box), centreY(box), SDL_Color{255, 255, 255, 255}, 16);
                deadBullets_.push_back(&b);
                deadBullets_.push_back(other);
            }
            return;
        }

        // Alien bullet.
        const SDL_FRect me = player_.box();
        if (player_.shieldLeft > 0) {
            const SDL_FRect bubble{me.x - 14, me.y - 18, me.w + 28, me.h + 24};
            if (engine::Collision::overlaps(box, bubble)) {
                explode(centreX(box), centreY(box), SDL_Color{120, 200, 255, 255}, 18);   // absorbed
                deadBullets_.push_back(&b);
                return;
            }
        } else if (player_.grace <= 0 && engine::Collision::overlaps(box, me)) {
            player_.grace = kRespawnGrace;   // at most one life per hit
            events_.raise(PlayerHit{centreX(me), centreY(me)});
            deadBullets_.push_back(&b);
            return;
        }
        if (block) {
            blocks_.destroy(block);
            deadBullets_.push_back(&b);
        }
    });
    for (Bullet* b : deadBullets_) if (bullets_.isLive(b)) bullets_.destroy(b);
}

void InvadersGame::explode(float x, float y, SDL_Color color, float size) {
    if (Explosion* e = explosions_.create()) {
        e->x = x;
        e->y = y;
        e->age = 0;
        e->color = color;
        e->size = size;
    }
}

// ---- event handlers -------------------------------------------------------------

void InvadersGame::onAlienDestroyed(const AlienDestroyed& e) {
    score_ += e.points;
    hiScore_ = std::max(hiScore_, score_);
    explode(e.x, e.y, kRowTint[e.row], 46);
    if (aliens_.size() == 0) events_.raise(WaveCleared{});
}

void InvadersGame::onPlayerHit(const PlayerHit& e) {
    if (state_ != State::Playing) return;
    lives_ = std::max(0, lives_ - 1);
    explode(e.x, e.y, SDL_Color{255, 255, 255, 255}, 70);
    if (lives_ == 0) finish(State::Lost);
}

void InvadersGame::finish(State state) {
    if (state_ != State::Playing) return;
    state_ = state;
    hiScore_ = std::max(hiScore_, score_);
    player_.move = 0;
}

int InvadersGame::playerBullets() const {
    int n = 0;
    bullets_.forEach([&](const Bullet& b) { n += b.owner == Owner::Player; });
    return n;
}

int InvadersGame::alienBullets() const {
    int n = 0;
    bullets_.forEach([&](const Bullet& b) { n += b.owner == Owner::Alien; });
    return n;
}

} // namespace invaders
