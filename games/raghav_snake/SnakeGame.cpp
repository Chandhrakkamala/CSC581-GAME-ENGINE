#include "SnakeGame.hpp"

#include "../arcade_kit/Draw.hpp"
#include "../arcade_kit/Scratch.hpp"
#include "engine/Input.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace snake {

namespace {

using arcade::capsule;
using arcade::disc;
using arcade::fillRect;
using arcade::rgb;
using arcade::text;
using arcade::textCentered;
using arcade::View;

constexpr float kCell = 36;
constexpr float kMargin = 24;
constexpr float kHud = 92;
constexpr std::size_t kParticleCapacity = 256;

struct Step { int dx, dy; };
Step delta(Dir d) {
    switch (d) {
        case Dir::Up: return {0, -1};
        case Dir::Down: return {0, 1};
        case Dir::Left: return {-1, 0};
        default: return {1, 0};
    }
}

const char* dirName(Dir d) {
    switch (d) {
        case Dir::Up: return "up";
        case Dir::Down: return "down";
        case Dir::Left: return "left";
        default: return "right";
    }
}

bool opposite(Dir a, Dir b) {
    const Step x = delta(a), y = delta(b);
    return x.dx == -y.dx && x.dy == -y.dy;
}

float fieldX() { return kMargin; }
float fieldY() { return kMargin + kHud; }
float centerX(float gx) { return fieldX() + (gx + 0.5f) * kCell; }
float centerY(float gy) { return fieldY() + (gy + 0.5f) * kCell; }

std::mt19937& fxRng() {
    static std::mt19937 rng(77);
    return rng;
}

} // namespace

SnakeGame::SnakeGame(engine::Engine& app, bool autopilot)
    : app_(app),
      board_({}, &app.gameTimeline()),
      particles_(engine::memory::ObjectAllocator<Particle>::Mode::Pool, kParticleCapacity),
      aiScratch_(8 * 1024),
      autopilot_(autopilot) {
    liveParticles_.reserve(kParticleCapacity);
    bodyPoints_.reserve(static_cast<std::size_t>(board_.config().width * board_.config().height) + 2);
    // Section 2: each arrow is a tap that turns; a double tap of the same
    // arrow within 220 ms is a sequence that dashes.
    const struct { SDL_Scancode key; const char* name; } arrows[] = {
        {SDL_SCANCODE_UP, "up"}, {SDL_SCANCODE_DOWN, "down"},
        {SDL_SCANCODE_LEFT, "left"}, {SDL_SCANCODE_RIGHT, "right"}};
    for (const auto& a : arrows) {
        patterns_.bindTap(a.key, a.name);
        patterns_.bindSequence({{a.key, a.key}, std::string("dash_") + a.name, 220'000});
    }
    startRound();
}

void SnakeGame::startRound() {
    board_.reset();
    patterns_.reset();
    inputs_.reset();
    phase_ = autopilot_ ? Phase::Playing : Phase::Ready;
    lastScore_ = 0;
    lastDashes_ = 0;
    overFor_ = 0;
    lastFoodX_ = board_.foodX();
    lastFoodY_ = board_.foodY();
}

void SnakeGame::update(float dt) {
    using engine::Input::isKeyJustPressed;
    clock_ += dt;
    shake_ = std::max(0.0f, shake_ - dt);
    if (isKeyJustPressed(SDL_SCANCODE_F3)) showMemory_ = !showMemory_;
    if (isKeyJustPressed(SDL_SCANCODE_R)) startRound();

    if (phase_ == Phase::Over) {
        overFor_ += dt;
        if (isKeyJustPressed(SDL_SCANCODE_SPACE) || (autopilot_ && overFor_ > 2.0f)) startRound();
        updateParticles(dt);
        return;
    }

    if (autopilot_) {
        steerAutomatically();
    } else {
        // The first arrow both starts the round and turns, because the
        // pattern system queues its event before the board's first step.
        patterns_.update(inputs_, board_.events(), app_.gameTimeline().getTime(), app_.timeScale());
        if (phase_ == Phase::Ready &&
            (isKeyJustPressed(SDL_SCANCODE_UP) || isKeyJustPressed(SDL_SCANCODE_DOWN) ||
             isKeyJustPressed(SDL_SCANCODE_LEFT) || isKeyJustPressed(SDL_SCANCODE_RIGHT))) {
            phase_ = Phase::Playing;
        }
    }

    if (phase_ == Phase::Playing) {
        lastFoodX_ = board_.foodX();
        lastFoodY_ = board_.foodY();
        board_.step(dt);
        if (board_.score() > lastScore_) {
            burst(static_cast<float>(lastFoodX_), static_cast<float>(lastFoodY_), rgb(250, 110, 96), 18, 260);
            lastScore_ = board_.score();
        }
        if (board_.dashes() > lastDashes_) {
            burst(static_cast<float>(board_.headX()), static_cast<float>(board_.headY()), rgb(250, 226, 120), 22, 340);
            lastDashes_ = board_.dashes();
        }
        if (board_.status() != Status::Playing) {
            phase_ = Phase::Over;
            best_ = std::max(best_, board_.score());
            burst(static_cast<float>(board_.headX()), static_cast<float>(board_.headY()), rgb(240, 240, 255), 40, 420);
            shake_ = 0.35f;
        }
    }
    updateParticles(dt);
}

// ---- effects (pooled) --------------------------------------------------------------

void SnakeGame::burst(float cellX, float cellY, SDL_FColor color, int count, float speed) {
    std::uniform_real_distribution<float> angle(0, 2 * arcade::kPi), scale(0.35f, 1.0f), life(0.35f, 0.7f);
    for (int i = 0; i < count; ++i) {
        const float a = angle(fxRng()), s = speed * scale(fxRng()), l = life(fxRng());
        Particle* p = particles_.create(Particle{centerX(cellX), centerY(cellY), std::cos(a) * s, std::sin(a) * s,
                                                l, l, 3.0f + 4.0f * scale(fxRng()), color});
        if (!p) return;  // full pool: drop the rest of this burst, never the game
        liveParticles_.push_back(p);
    }
}

void SnakeGame::updateParticles(float dt) {
    for (std::size_t i = 0; i < liveParticles_.size();) {
        Particle& p = *liveParticles_[i];
        p.life -= dt;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.vx *= 1.0f - 3.0f * dt;
        p.vy *= 1.0f - 3.0f * dt;
        if (p.life <= 0) {
            particles_.destroy(liveParticles_[i]);
            liveParticles_[i] = liveParticles_.back();
            liveParticles_.pop_back();
        } else {
            ++i;
        }
    }
}

// ---- autopilot ---------------------------------------------------------------------

// Free cells reachable from (x, y): a breadth-first flood fill whose visited
// map and queue are borrowed from stack scratch memory for this call only.
int SnakeGame::reachableFrom(int x, int y) {
    const int w = board_.config().width, h = board_.config().height;
    arcade::ScratchScope scope(aiScratch_);
    auto* seen = arcade::scratchArray<std::uint8_t>(aiScratch_, static_cast<std::size_t>(w * h));
    auto* queue = arcade::scratchArray<int>(aiScratch_, static_cast<std::size_t>(w * h));
    int head = 0, tail = 0;
    queue[tail++] = y * w + x;
    seen[y * w + x] = 1;
    while (head < tail) {
        const int i = queue[head++];
        const int cx = i % w, cy = i / w;
        const Step steps[] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
        for (const auto& s : steps) {
            const int nx = cx + s.dx, ny = cy + s.dy;
            if (nx < 0 || ny < 0 || nx >= w || ny >= h || board_.occupied(nx, ny) || seen[ny * w + nx]) continue;
            seen[ny * w + nx] = 1;
            queue[tail++] = ny * w + nx;
        }
    }
    return tail;
}

// Heads for the food along moves that keep enough open space to survive;
// dashes down long straight runs to show off the sequence.
void SnakeGame::steerAutomatically() {
    if (board_.status() != Status::Playing || board_.nextHeading() != board_.heading()) return;
    const int w = board_.config().width, h = board_.config().height;
    const int hx = board_.headX(), hy = board_.headY();
    Dir best = board_.heading();
    int bestScore = -1 << 30;
    for (Dir d : {Dir::Up, Dir::Down, Dir::Left, Dir::Right}) {
        if (opposite(d, board_.heading())) continue;
        const int nx = hx + delta(d).dx, ny = hy + delta(d).dy;
        if (nx < 0 || ny < 0 || nx >= w || ny >= h || board_.occupied(nx, ny)) continue;
        const int room = reachableFrom(nx, ny);
        const int distance = std::abs(board_.foodX() - nx) + std::abs(board_.foodY() - ny);
        const bool safe = room >= board_.length() + 2;
        const int score = (safe ? 100000 : 0) + (safe ? -distance * 10 : room) + (d == board_.heading() ? 1 : 0);
        if (score > bestScore) { bestScore = score; best = d; }
    }
    if (best != board_.heading()) {
        inputs_.trigger(board_.events(), dirName(best));
        return;
    }
    // Straight at the food, far away, with three clear cells: dash.
    const Step s = delta(best);
    const int dx = board_.foodX() - hx, dy = board_.foodY() - hy;
    const bool aligned = (s.dx != 0 && dy == 0 && dx * s.dx >= 6) || (s.dy != 0 && dx == 0 && dy * s.dy >= 6);
    if (aligned && board_.dashReady()) inputs_.trigger(board_.events(), std::string("dash_") + dirName(best));
}

// ---- drawing -----------------------------------------------------------------------

void SnakeGame::render(SDL_Renderer* r, int width, int height) const {
    const auto& cfg = board_.config();
    const float fieldW = static_cast<float>(cfg.width) * kCell, fieldH = static_cast<float>(cfg.height) * kCell;
    const float canvasW = fieldW + 2 * kMargin, canvasH = fieldY() + fieldH + kMargin + 44;
    View v = View::fit(r, width, height, canvasW, canvasH);
    arcade::clear(r, rgb(12, 18, 15));
    if (shake_ > 0) {
        v.ox += std::sin(clock_ * 90) * shake_ * 14;
        v.oy += std::cos(clock_ * 77) * shake_ * 10;
    }

    // Field: a soft checkerboard so motion is easy to read.
    fillRect(r, v, fieldX() - 6, fieldY() - 6, fieldW + 12, fieldH + 12, rgb(34, 54, 44));
    for (int y = 0; y < cfg.height; ++y)
        for (int x = 0; x < cfg.width; ++x)
            fillRect(r, v, fieldX() + x * kCell, fieldY() + y * kCell, kCell, kCell,
                     (x + y) % 2 ? rgb(22, 36, 29) : rgb(26, 42, 34));

    // Food: a pulsing apple.
    const float pulse = 1.0f + 0.07f * std::sin(clock_ * 6);
    const float fx = centerX(static_cast<float>(board_.foodX())), fy = centerY(static_cast<float>(board_.foodY()));
    disc(r, v, fx, fy + 2, kCell * 0.34f * pulse, rgb(160, 40, 44));
    disc(r, v, fx, fy, kCell * 0.33f * pulse, rgb(236, 76, 72));
    disc(r, v, fx - kCell * 0.11f, fy - kCell * 0.1f, kCell * 0.08f, rgb(255, 255, 255, 0.55f));
    fillRect(r, v, fx - 1.5f, fy - kCell * 0.44f, 3, kCell * 0.14f, rgb(110, 80, 50));
    disc(r, v, fx + kCell * 0.1f, fy - kCell * 0.36f, kCell * 0.09f, rgb(96, 190, 96));

    // Body: segment centers from tail to head, with the head pushed ahead and
    // the tail pulled forward by the move progress, so motion looks smooth.
    bodyPoints_.clear();
    board_.forEachSegment([&](const Segment& s) {
        bodyPoints_.push_back({centerX(static_cast<float>(s.x)), centerY(static_cast<float>(s.y))});
    });
    const bool moving = phase_ == Phase::Playing && board_.status() == Status::Playing;
    const float p = moving ? board_.moveProgress() : 0.0f;
    const Step next = delta(board_.nextHeading());
    const int ahx = board_.headX() + next.dx, ahy = board_.headY() + next.dy;
    if (moving && ahx >= 0 && ahy >= 0 && ahx < cfg.width && ahy < cfg.height) {
        bodyPoints_.back().x += next.dx * kCell * p;
        bodyPoints_.back().y += next.dy * kCell * p;
    }
    if (moving && !board_.growing() && bodyPoints_.size() >= 2) {
        bodyPoints_[0].x += (bodyPoints_[1].x - bodyPoints_[0].x) * p;
        bodyPoints_[0].y += (bodyPoints_[1].y - bodyPoints_[0].y) * p;
    }
    const std::size_t n = bodyPoints_.size();
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const float t = n > 2 ? static_cast<float>(i) / static_cast<float>(n - 2) : 1.0f;
        const SDL_FColor c = rgb(static_cast<int>(40 + 70 * t), static_cast<int>(120 + 100 * t), static_cast<int>(80 + 60 * t));
        capsule(r, v, bodyPoints_[i].x, bodyPoints_[i].y, bodyPoints_[i + 1].x, bodyPoints_[i + 1].y, kCell * 0.36f, c);
    }

    // Head with eyes looking where it is going; a ring when the dash is ready.
    const SDL_FPoint head = bodyPoints_.back();
    if (board_.dashReady() && moving) disc(r, v, head.x, head.y, kCell * 0.52f, rgb(250, 226, 120, 0.22f));
    disc(r, v, head.x, head.y, kCell * 0.44f, rgb(250, 226, 120));
    const float fxd = static_cast<float>(next.dx), fyd = static_cast<float>(next.dy);
    for (float side : {-1.0f, 1.0f}) {
        const float ex = head.x + fxd * kCell * 0.14f - fyd * side * kCell * 0.19f;
        const float ey = head.y + fyd * kCell * 0.14f + fxd * side * kCell * 0.19f;
        disc(r, v, ex, ey, kCell * 0.11f, rgb(255, 255, 255));
        disc(r, v, ex + fxd * kCell * 0.04f, ey + fyd * kCell * 0.04f, kCell * 0.055f, rgb(20, 24, 22));
    }

    for (const Particle* q : liveParticles_) {
        const float k = std::clamp(q->life / q->maxLife, 0.0f, 1.0f);
        disc(r, v, q->x, q->y, q->size * (0.4f + 0.6f * k), arcade::withAlpha(q->color, k));
    }

    // HUD.
    const SDL_FColor ink = rgb(226, 238, 230), dim = rgb(140, 170, 152), accent = rgb(250, 226, 120);
    text(r, v, kMargin, kMargin, "SNAKE", accent, 3.4f);
    char buf[96];
    std::snprintf(buf, sizeof buf, "SCORE %d", board_.score());
    text(r, v, kMargin + 190, kMargin + 2, buf, ink, 2.0f);
    std::snprintf(buf, sizeof buf, "BEST %d", std::max(best_, board_.score()));
    text(r, v, kMargin + 190, kMargin + 30, buf, dim, 1.6f);
    std::snprintf(buf, sizeof buf, "LENGTH %d   SPEED %.1f/s", board_.length(), board_.movesPerSecond());
    text(r, v, kMargin + 360, kMargin + 2, buf, ink, 1.6f);

    // Dash meter: fills while the cooldown runs out.
    const float meterX = kMargin + 360, meterY = kMargin + 30, meterW = 200;
    const float fill = 1.0f - board_.dashCooldownLeft() / cfg.dashCooldownSeconds;
    text(r, v, meterX, meterY, "DASH", dim, 1.6f);
    fillRect(r, v, meterX + 76, meterY - 1, meterW, 14, rgb(34, 54, 44));
    fillRect(r, v, meterX + 76, meterY - 1, meterW * std::clamp(fill, 0.0f, 1.0f), 14,
             board_.dashReady() ? accent : rgb(150, 130, 70));
    text(r, v, meterX + 86 + meterW, meterY, board_.dashReady() ? "READY" : "...", board_.dashReady() ? accent : dim, 1.6f);
    text(r, v, kMargin, kMargin + 58, "ARROWS turn   double-tap = dash   P pause   R restart   F3 memory", dim, 1.3f);

    if (showMemory_) {
        const auto seg = board_.memory();
        const auto fx2 = particles_.stats();
        const auto food = board_.scratchMemory();
        const auto ai = aiScratch_.stats();
        std::snprintf(buf, sizeof buf, "segment pool %zu/%zu   allocs %zu   frees %zu   heap %zu",
                      seg.live, seg.capacity, seg.allocations, seg.frees, seg.heapAllocations);
        text(r, v, kMargin, fieldY() + fieldH + 14, buf, dim, 1.3f);
        std::snprintf(buf, sizeof buf, "particle pool %zu/%zu peak %zu refused %zu   scratch: food %zu B, autopilot %zu B",
                      fx2.live, fx2.capacity, fx2.peak, fx2.failedAllocations, food.peak, ai.peak);
        text(r, v, kMargin, fieldY() + fieldH + 32, buf, dim, 1.3f);
    }

    // Overlays.
    const float cx = fieldX() + fieldW / 2, cy = fieldY() + fieldH / 2;
    if (phase_ == Phase::Ready) {
        // Below the middle row, so the waiting snake stays visible.
        const float by = fieldY() + fieldH * 0.72f;
        fillRect(r, v, fieldX(), by - 60, fieldW, 120, rgb(8, 12, 10, 0.78f));
        textCentered(r, v, cx, by - 36, "PRESS AN ARROW TO START", accent, 2.6f);
        textCentered(r, v, cx, by + 8, "double-tap the way you are going to dash", ink, 1.6f);
    } else if (phase_ == Phase::Over) {
        fillRect(r, v, fieldX(), cy - 80, fieldW, 160, rgb(8, 12, 10, 0.82f));
        textCentered(r, v, cx, cy - 56, "GAME OVER", rgb(236, 76, 72), 4.0f);
        std::snprintf(buf, sizeof buf, "score %d   best %d", board_.score(), best_);
        textCentered(r, v, cx, cy + 2, buf, ink, 2.0f);
        textCentered(r, v, cx, cy + 36, "SPACE or R to play again", dim, 1.6f);
    } else if (app_.isPaused()) {
        arcade::banner(r, v, fieldX(), fieldW, cy, "PAUSED", ink);
    }
}

} // namespace snake
