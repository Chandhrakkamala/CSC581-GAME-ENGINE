#include "BubbleGame.hpp"

#include "engine/Input.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace bubble {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kPanelWidth = 250;
constexpr float kMargin = 24;

BoardConfig gameConfig() {
    BoardConfig c;
    c.left = kMargin;
    c.top = 72;
    return c;
}

// ---- drawing helpers ----------------------------------------------------------

struct View {
    float scale = 1, ox = 0, oy = 0;  // canvas units -> render units
};

SDL_FColor rgb(int r, int g, int b, float a = 1.0f) {
    return {r / 255.0f, g / 255.0f, b / 255.0f, a};
}

SDL_FColor colorOf(Color color) {
    switch (color) {
        case Color::Red: return rgb(236, 84, 96);
        case Color::Green: return rgb(86, 204, 128);
        case Color::Blue: return rgb(74, 140, 236);
        case Color::Yellow: return rgb(246, 204, 70);
        case Color::Purple: return rgb(170, 104, 222);
        default: return rgb(150, 150, 160);
    }
}

SDL_FColor lighter(SDL_FColor c, float k) {
    return {c.r + (1 - c.r) * k, c.g + (1 - c.g) * k, c.b + (1 - c.b) * k, c.a};
}

void setColor(SDL_Renderer* r, SDL_FColor c) {
    SDL_SetRenderDrawColorFloat(r, c.r, c.g, c.b, c.a);
}

// Filled circle as a triangle fan. `colors` (optional) gives each rim vertex
// its own color, which draws the rainbow bubble.
void disc(SDL_Renderer* r, const View& v, float x, float y, float radius, SDL_FColor center,
          const std::vector<SDL_FColor>* rim = nullptr) {
    constexpr int kSegments = 28;
    std::array<SDL_Vertex, kSegments + 1> verts{};
    std::array<int, kSegments * 3> indices{};
    verts[0] = {{x + v.ox, y + v.oy}, center, {0, 0}};
    for (int i = 0; i < kSegments; ++i) {
        const float a = 2 * kPi * static_cast<float>(i) / kSegments;
        const SDL_FColor c = rim ? (*rim)[static_cast<std::size_t>(i) % rim->size()] : center;
        verts[static_cast<std::size_t>(i + 1)] = {{x + v.ox + radius * std::cos(a), y + v.oy + radius * std::sin(a)}, c, {0, 0}};
        indices[static_cast<std::size_t>(i * 3)] = 0;
        indices[static_cast<std::size_t>(i * 3 + 1)] = i + 1;
        indices[static_cast<std::size_t>(i * 3 + 2)] = (i + 1) % kSegments + 1;
    }
    SDL_RenderGeometry(r, nullptr, verts.data(), static_cast<int>(verts.size()), indices.data(),
                       static_cast<int>(indices.size()));
}

void fillRect(SDL_Renderer* r, const View& v, float x, float y, float w, float h, SDL_FColor c) {
    setColor(r, c);
    const SDL_FRect rect{x + v.ox, y + v.oy, w, h};
    SDL_RenderFillRect(r, &rect);
}

// Debug-font text; `size` multiplies the 8 px font.
void text(SDL_Renderer* r, const View& v, float x, float y, const std::string& s, SDL_FColor c, float size = 1.5f) {
    setColor(r, c);
    SDL_SetRenderScale(r, v.scale * size, v.scale * size);
    SDL_RenderDebugText(r, (x + v.ox) / size, (y + v.oy) / size, s.c_str());
    SDL_SetRenderScale(r, v.scale, v.scale);
}

void drawBubble(SDL_Renderer* r, const View& v, float x, float y, float radius, Kind kind, Color color,
                float alpha = 1.0f) {
    if (kind == Kind::Rainbow) {
        static const std::vector<SDL_FColor> bands{
            colorOf(Color::Red), colorOf(Color::Yellow), colorOf(Color::Green),
            colorOf(Color::Blue), colorOf(Color::Purple)};
        disc(r, v, x, y, radius, rgb(255, 255, 255, alpha), &bands);
    } else if (kind == Kind::Bomb) {
        disc(r, v, x, y, radius, rgb(255, 140, 40, alpha));
        disc(r, v, x, y, radius * 0.72f, rgb(30, 30, 36, alpha));
        fillRect(r, v, x - 2, y - radius * 0.95f, 4, radius * 0.5f, rgb(255, 210, 90, alpha));
    } else if (kind == Kind::Stone) {
        disc(r, v, x, y, radius, rgb(96, 98, 110, alpha));
        disc(r, v, x, y, radius * 0.78f, rgb(128, 130, 144, alpha));
        fillRect(r, v, x - radius * 0.5f, y - 1.5f, radius, 3, rgb(84, 86, 98, alpha));
        fillRect(r, v, x - 1.5f, y - radius * 0.5f, 3, radius, rgb(84, 86, 98, alpha));
        return;
    } else {
        SDL_FColor c = colorOf(color);
        c.a = alpha;
        SDL_FColor edge = c;
        edge.r *= 0.7f; edge.g *= 0.7f; edge.b *= 0.7f;
        disc(r, v, x, y, radius, edge);
        disc(r, v, x, y, radius * 0.88f, c);
    }
    SDL_FColor shine = rgb(255, 255, 255, 0.45f * alpha);
    disc(r, v, x - radius * 0.32f, y - radius * 0.34f, radius * 0.26f, shine);
}

const char* kindName(Kind kind) {
    switch (kind) {
        case Kind::Rainbow: return "RAINBOW";
        case Kind::Bomb: return "BOMB";
        case Kind::Stone: return "STONE";
        default: return "";
    }
}

} // namespace

// ---- game -------------------------------------------------------------------------

BubbleGame::BubbleGame(engine::Engine& app, bool autopilot)
    : app_(app), board_(gameConfig(), levelOne(), &app.gameTimeline()), autopilot_(autopilot) {
    using engine::input::ChordPolicy;
    patterns_.bindTap(SDL_SCANCODE_SPACE, "fire");
    patterns_.bindTap(SDL_SCANCODE_UP, "fire");
    patterns_.bindTap(SDL_SCANCODE_DOWN, "swap");
    // Section 2: the chord. Left and Right each rotate the gun; pressed
    // together they fire a bomb. Overlay: rotation must never lag behind.
    patterns_.bindChord({{SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}, "bomb", 120'000, ChordPolicy::Overlay});
    patterns_.bindChord({{SDL_SCANCODE_A, SDL_SCANCODE_D}, "bomb", 120'000, ChordPolicy::Overlay});
}

void BubbleGame::update(float dt) {
    using engine::Input::isKeyJustPressed;
    using engine::Input::isKeyPressed;
    if (isKeyJustPressed(SDL_SCANCODE_R)) board_.reset();
    if (isKeyJustPressed(SDL_SCANCODE_F3)) showMemory_ = !showMemory_;

    if (autopilot_) {
        autopilot(dt);
    } else {
        const float right = (isKeyPressed(SDL_SCANCODE_RIGHT) || isKeyPressed(SDL_SCANCODE_D)) ? 1.0f : 0.0f;
        const float left = (isKeyPressed(SDL_SCANCODE_LEFT) || isKeyPressed(SDL_SCANCODE_A)) ? 1.0f : 0.0f;
        inputs_.set(board_.events(), "aim", right - left);  // both held = 0: the chord also stops rotation
        patterns_.update(inputs_, board_.events(), app_.gameTimeline().getTime(), app_.timeScale());
    }
    board_.step(dt);
}

// Aims at a bubble of the loaded color (or anywhere for specials) and fires
// every 0.7 s. Only for demos and screenshot captures.
void BubbleGame::autopilot(float dt) {
    autoTimer_ += dt;
    if (board_.status() != Status::Playing) {
        if (autoTimer_ > 2.5f) { board_.reset(); autoTimer_ = 0; }
        return;
    }
    if (autoTimer_ < 0.7f || board_.shot()) return;
    autoTimer_ = 0;
    std::vector<Point> targets;
    for (int r = 0; r < board_.rows(); ++r)
        for (int c = 0; c < board_.columnsIn(r); ++c) {
            const Cell& cell = board_.cell(r, c);
            if (cell.occupied() && (board_.currentKind() != Kind::Normal || cell.color == board_.currentColor()))
                targets.push_back(board_.cellCenter(r, c));
        }
    float angle = std::uniform_real_distribution<float>(-60, 60)(autoRng_);
    if (!targets.empty()) {
        const Point t = targets[std::uniform_int_distribution<std::size_t>(0, targets.size() - 1)(autoRng_)];
        const Point g = board_.gun();
        angle = std::atan2(t.x - g.x, g.y - t.y + board_.config().radius) * 180 / kPi;
    }
    board_.setAimDegrees(angle);
    if (board_.bombReady()) inputs_.trigger(board_.events(), "bomb");
    else inputs_.trigger(board_.events(), "fire");
}

void BubbleGame::render(SDL_Renderer* r, int width, int height) const {
    const BoardConfig& cfg = board_.config();
    const float R = cfg.radius;
    const Point gun = board_.gun();
    const float fieldW = board_.width();
    const float canvasW = kMargin + fieldW + kMargin + kPanelWidth + kMargin;
    const float canvasH = gun.y + 2.2f * R + kMargin;

    View v;
    v.scale = std::min(static_cast<float>(width) / canvasW, static_cast<float>(height) / canvasH);
    v.ox = (static_cast<float>(width) / v.scale - canvasW) / 2;
    v.oy = (static_cast<float>(height) / v.scale - canvasH) / 2;
    SDL_SetRenderScale(r, v.scale, v.scale);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    setColor(r, rgb(16, 19, 34));
    SDL_RenderClear(r);

    // Playfield, with the ceiling drawn as a slab that grows as it lowers.
    const float left = cfg.left, top = cfg.top;
    fillRect(r, v, left - 8, top - 8, fieldW + 16, canvasH - top - kMargin + 8, rgb(26, 31, 54));
    const float ceilingBottom = board_.cellCenter(0, 0).y - R;
    fillRect(r, v, left - 8, top - 8, fieldW + 16, ceilingBottom - top + 8, rgb(58, 66, 104));
    for (float x = left; x < left + fieldW; x += 24) {
        fillRect(r, v, x, ceilingBottom - 4, 12, 4, rgb(88, 98, 150));
    }

    // Deadline.
    const float deadline = board_.deadlineY();
    for (float x = left; x < left + fieldW; x += 18) fillRect(r, v, x, deadline, 10, 2, rgb(236, 84, 96, 0.8f));

    // Aim preview (dots along the traced path).
    if (board_.status() == Status::Playing && !board_.shot()) {
        std::array<Point, 8> path{};
        const int n = board_.tracePath(path.data(), static_cast<int>(path.size()));
        for (int i = 0; i + 1 < n; ++i) {
            const float dx = path[i + 1].x - path[i].x, dy = path[i + 1].y - path[i].y;
            const float len = std::hypot(dx, dy);
            for (float d = 18; d < len; d += 18) {
                disc(r, v, path[i].x + dx * d / len, path[i].y + dy * d / len, 2.6f, rgb(220, 226, 255, 0.55f));
            }
        }
    }

    // Grid.
    for (int row = 0; row < board_.rows(); ++row) {
        for (int col = 0; col < board_.columnsIn(row); ++col) {
            const Cell& c = board_.cell(row, col);
            if (!c.occupied()) continue;
            const Point p = board_.cellCenter(row, col);
            drawBubble(r, v, p.x, p.y, R - 1, c.kind, c.color);
        }
    }

    // Pooled effects.
    for (const FallingBubble* f : board_.falling()) {
        const float k = f->popping ? std::max(0.0f, 1 - f->age / 0.22f) : 1.0f;
        drawBubble(r, v, f->x, f->y, (R - 1) * (f->popping ? 0.6f + 0.6f * (1 - k) : 1.0f), f->kind, f->color,
                   f->popping ? k : 1.0f);
    }
    for (const Spark* s : board_.sparks()) {
        SDL_FColor c = lighter(colorOf(s->color), 0.35f);
        c.a = std::clamp(s->life / 0.45f, 0.0f, 1.0f);
        fillRect(r, v, s->x - 3, s->y - 3, 6, 6, c);
    }

    // Gun first, then the shot, so a shot that just left the barrel is
    // drawn on top of the gun base instead of hidden under it.
    const float rad = board_.aimDegrees() * kPi / 180;
    for (int i = 0; i < 9; ++i) {
        const float d = 10 + static_cast<float>(i) * 6;
        disc(r, v, gun.x + std::sin(rad) * d * 1.4f, gun.y - std::cos(rad) * d * 1.4f, 7, rgb(190, 198, 230));
    }
    disc(r, v, gun.x, gun.y + 6, R * 1.5f, rgb(58, 66, 104));
    if (!board_.shot()) drawBubble(r, v, gun.x, gun.y, R - 1, board_.currentKind(), board_.currentColor());
    if (const auto& shot = board_.shot()) drawBubble(r, v, shot->x, shot->y, R - 1, shot->kind, shot->color);

    // Side panel.
    const float px = left + fieldW + kMargin + 8;
    const SDL_FColor ink = rgb(230, 234, 250), dim = rgb(150, 158, 190), accent = rgb(246, 204, 70);
    text(r, v, px, top - 4, "BUBBLE", accent, 3.2f);
    text(r, v, px, top + 26, "BURST", accent, 3.2f);
    text(r, v, px, top + 76, "SCORE", dim);
    text(r, v, px, top + 94, std::to_string(board_.score()), ink, 3.0f);

    text(r, v, px, top + 140, "NEXT", dim);
    drawBubble(r, v, px + 22, top + 176, R - 1, board_.nextKind(), board_.nextColor());
    text(r, v, px + 54, top + 170, kindName(board_.nextKind()), ink);

    text(r, v, px, top + 216, "BOMB  (LEFT+RIGHT)", dim);
    for (int i = 0; i < cfg.bombCost; ++i) {
        const bool lit = i < board_.bombCharge();
        disc(r, v, px + 14 + static_cast<float>(i) * 30, top + 246, 10,
             lit ? rgb(255, 140, 40) : rgb(58, 66, 104));
    }
    if (board_.bombReady()) text(r, v, px + 100, top + 240, "READY!", rgb(255, 140, 40));

    char lowering[48];
    std::snprintf(lowering, sizeof lowering, "CEILING DROPS IN %.1fs", std::max(0.0f, board_.secondsUntilLowering()));
    text(r, v, px, top + 278, lowering, dim);

    text(r, v, px, top + 318, "LEFT/RIGHT  aim", dim);
    text(r, v, px, top + 336, "SPACE       fire", dim);
    text(r, v, px, top + 354, "DOWN        swap", dim);
    text(r, v, px, top + 372, "P pause  R restart", dim);

    if (showMemory_) {
        const MemoryReport m = board_.memory();
        char line[96];
        float y = top + 414;
        text(r, v, px, y, "MEMORY (F3)", accent);
        std::snprintf(line, sizeof line, "pop pool %zu/%zu peak %zu", m.falling.live, m.falling.capacity, m.falling.peak);
        text(r, v, px, y += 20, line, dim, 1.2f);
        std::snprintf(line, sizeof line, "spark pool %zu/%zu peak %zu", m.sparks.live, m.sparks.capacity, m.sparks.peak);
        text(r, v, px, y += 16, line, dim, 1.2f);
        std::snprintf(line, sizeof line, "sparks refused %zu", m.sparks.failedAllocations);
        text(r, v, px, y += 16, line, dim, 1.2f);
        std::snprintf(line, sizeof line, "heap fallbacks %zu", m.falling.heapAllocations + m.sparks.heapAllocations);
        text(r, v, px, y += 16, line, dim, 1.2f);
        std::snprintf(line, sizeof line, "scratch peak %zu B", m.scratch.peak);
        text(r, v, px, y += 16, line, dim, 1.2f);
    }

    if (app_.isPaused()) {
        text(r, v, left + fieldW / 2 - 84, top + 260, "PAUSED", ink, 4.0f);
    }
    if (board_.status() != Status::Playing) {
        fillRect(r, v, left, top + 220, fieldW, 120, rgb(10, 12, 24, 0.82f));
        const bool won = board_.status() == Status::Won;
        text(r, v, left + fieldW / 2 - (won ? 112 : 144), top + 246, won ? "CLEARED!" : "GAME OVER", won ? accent : rgb(236, 84, 96), 4.0f);
        text(r, v, left + fieldW / 2 - 108, top + 300, "press R to play again", ink);
    }
}

} // namespace bubble
