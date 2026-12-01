#include "BreakerRender.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace breaker {

namespace {
constexpr float kGlyph = 8.0f;   // SDL_RenderDebugText glyphs are 8x8

void fill(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
}

void outline(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderRect(r, &rect);
}

SDL_Color shade(SDL_Color c, int d, Uint8 alpha = 255) {
    return SDL_Color{static_cast<Uint8>(std::clamp(c.r + d, 0, 255)), static_cast<Uint8>(std::clamp(c.g + d, 0, 255)),
                     static_cast<Uint8>(std::clamp(c.b + d, 0, 255)), alpha};
}

void text(SDL_Renderer* r, float x, float y, const std::string& s, float scale, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_SetRenderScale(r, scale, scale);
    SDL_RenderDebugText(r, x / scale, y / scale, s.c_str());
    SDL_SetRenderScale(r, 1.0f, 1.0f);
}

float textWidth(const std::string& s, float scale) { return static_cast<float>(s.size()) * kGlyph * scale; }

void centred(SDL_Renderer* r, float y, const std::string& s, float scale, SDL_Color c) {
    text(r, (kViewWidth - textWidth(s, scale)) * 0.5f, y, s, scale, c);
}

std::string padded(int value, int digits) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%0*d", digits, value);
    return buffer;
}

std::string ability(const char* keys, const char* name, float cooldown, float active = 0) {
    char buffer[64];
    if (active > 0) std::snprintf(buffer, sizeof buffer, "%s %s ON", keys, name);
    else if (cooldown >= 0.05f) std::snprintf(buffer, sizeof buffer, "%s %s %.1fs", keys, name, cooldown);
    else std::snprintf(buffer, sizeof buffer, "%s %s READY", keys, name);
    return buffer;
}

// A brick in the same style as Vampire Survivors' crypt wall: the colour, dark
// mortar lines in a half-offset brick pattern, and a lit top edge for depth.
void drawBrick(SDL_Renderer* r, const Brick& b) {
    const SDL_Color c = kRowColor[b.row];
    const SDL_FRect box = b.box();
    const SDL_Color dark = shade(c, -60), light = shade(c, 45);
    fill(r, box, c);
    // Mortar: one horizontal line, and vertical joints offset between halves.
    const float half = box.h * 0.5f;
    fill(r, SDL_FRect{box.x, box.y + half - 1, box.w, 2}, dark);
    for (float x = 26; x < box.w - 4; x += 26) fill(r, SDL_FRect{box.x + x - 1, box.y, 2, half}, dark);
    for (float x = 13; x < box.w - 4; x += 26) fill(r, SDL_FRect{box.x + x - 1, box.y + half, 2, half}, dark);
    fill(r, SDL_FRect{box.x, box.y, box.w, 4}, light);   // lit top edge
    outline(r, box, shade(c, -90));
    if (b.maxHits > 1 && b.hitsLeft == b.maxHits) {   // tough: two light studs
        fill(r, SDL_FRect{box.x + 6, box.y + box.h - 8, 4, 4}, light);
        fill(r, SDL_FRect{box.x + box.w - 10, box.y + box.h - 8, 4, 4}, light);
    }
    if (b.hitsLeft < b.maxHits) {   // cracked: a dark zig-zag across the face
        SDL_SetRenderDrawColor(r, 20, 10, 10, 255);
        const SDL_FPoint crack[] = {{box.x + 12, box.y + 3}, {box.x + 28, box.y + 12}, {box.x + 38, box.y + 7},
                                    {box.x + 52, box.y + 18}, {box.x + 66, box.y + 10}};
        SDL_RenderLines(r, crack, 5);
    }
}

void drawBall(SDL_Renderer* r, const Ball& b) {
    const float radius = kBallSize * 0.5f, cx = b.x + radius, cy = b.y + radius;
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    for (float dy = -radius; dy <= radius; dy += 1.0f) {   // a filled circle, one line per pixel row
        const float half = std::sqrt(std::max(0.0f, radius * radius - dy * dy));
        SDL_RenderLine(r, cx - half, cy + dy, cx + half, cy + dy);
    }
}

void drawPowerUp(SDL_Renderer* r, const PowerUp& p) {
    const SDL_Color c = p.kind == PowerUpKind::Grow ? SDL_Color{90, 220, 120, 255}
                      : p.kind == PowerUpKind::Multi ? SDL_Color{230, 110, 230, 255}
                                                     : SDL_Color{90, 200, 255, 255};
    const char* letter = p.kind == PowerUpKind::Grow ? "G" : p.kind == PowerUpKind::Multi ? "M" : "S";
    const SDL_FRect box = p.box();
    fill(r, box, shade(c, -40));
    fill(r, SDL_FRect{box.x, box.y, box.w, 4}, shade(c, 50));
    outline(r, box, c);
    text(r, box.x + (box.w - kGlyph * 1.5f) * 0.5f, box.y + 3, letter, 1.5f, SDL_Color{255, 255, 255, 255});
}

void drawPaddle(SDL_Renderer* r, const Paddle& p, double seconds) {
    const SDL_FRect box = p.box();
    const SDL_Color base = p.growLeft > 0 ? SDL_Color{255, 200, 90, 255} : SDL_Color{215, 215, 235, 255};
    if (p.dashTrail > 0) {   // afterimage where the dash started
        const auto a = static_cast<Uint8>(160.0f * p.dashTrail / 0.18f);
        fill(r, SDL_FRect{p.dashFromCentre - box.w * 0.5f, box.y, box.w, box.h}, SDL_Color{120, 200, 255, a});
    }
    fill(r, box, base);
    fill(r, SDL_FRect{box.x, box.y, box.w, 4}, shade(base, 40));
    outline(r, box, shade(base, -90));
    if (p.catchLeft > 0) {   // A + D: a sticky, glowing top
        const auto pulse = static_cast<Uint8>(150 + 100 * std::sin(seconds * 12.0));
        outline(r, SDL_FRect{box.x - 3, box.y - 3, box.w + 6, box.h + 6}, SDL_Color{120, 220, 255, pulse});
        for (float x = box.x + 8; x < box.x + box.w - 4; x += 16) fill(r, SDL_FRect{x, box.y - 3, 6, 3}, SDL_Color{120, 220, 255, 255});
    }
}
// The start screen: how to play, the bricks and power-ups, the keys and chords.
void drawTitle(SDL_Renderer* r, const View& view) {
    const SDL_Color white{235, 235, 235, 255}, dim{150, 150, 170, 255}, gold{255, 220, 120, 255},
                    cyan{110, 235, 255, 255};
    fill(r, SDL_FRect{0, 0, kViewWidth, kViewHeight}, SDL_Color{0, 0, 0, 235});
    centred(r, 36, "BRICK BREAKER", 5.0f, SDL_Color{240, 130, 40, 255});
    centred(r, 88, "BREAK THE WALL", 2.0f, dim);

    // Bricks and their points (left), power-ups (right).
    text(r, 250, 124, "BRICKS", 2.0f, gold);
    const struct { int row; const char* label; } samples[] = {
        {0, "80 POINTS  (2 HITS)"}, {2, "60 POINTS"}, {4, "40 POINTS"}, {7, "10 POINTS"}};
    for (int i = 0; i < 4; ++i) {
        Brick b;
        b.row = samples[i].row;
        b.x = 250;
        b.y = 150.0f + i * 32.0f;
        b.maxHits = b.hitsLeft = samples[i].row < kToughRows ? 2 : 1;
        drawBrick(r, b);
        text(r, 350, b.y + 4, samples[i].label, 2.0f, white);
    }
    text(r, 720, 124, "POWER-UPS  (CATCH THEM)", 2.0f, gold);
    const struct { PowerUpKind kind; const char* label; } powers[] = {
        {PowerUpKind::Grow, "WIDER PADDLE  10 S"}, {PowerUpKind::Multi, "THREE BALLS"},
        {PowerUpKind::Slow, "SLOWER BALL   8 S"}};
    for (int i = 0; i < 3; ++i) {
        PowerUp p;
        p.kind = powers[i].kind;
        p.x = 720;
        p.y = 153.0f + i * 32.0f;
        drawPowerUp(r, p);
        text(r, 780, p.y + 1, powers[i].label, 2.0f, white);
    }

    // Keys.
    const float left = 250, keys = 450;
    float y = 300;
    const auto row = [&](const std::string& what, const std::string& key, SDL_Color colour) {
        text(r, left, y, what, 2.0f, dim);
        text(r, keys, y, key, 2.0f, colour);
        y += 26;
    };
    text(r, left, y, "CONTROLS", 2.0f, gold);
    y += 30;
    row("MOVE", "A / D   OR   LEFT / RIGHT", white);
    row("LAUNCH", "SPACE", white);
    y += 8;
    text(r, left, y, "SPECIAL MOVES  (PRESS TOGETHER / DOUBLE TAP)", 2.0f, gold);
    y += 30;
    row("CATCH", "A + D   BALL STICKS, SPACE LAUNCHES  (CHORD)", cyan);
    row("DASH LEFT", "A, A    JUMP LEFT                    (SEQUENCE)", cyan);
    row("DASH RIGHT", "D, D    JUMP RIGHT                   (SEQUENCE)", cyan);
    y += 8;
    centred(r, y, "P PAUSE   R RESTART   ESC QUIT", 1.5f, dim);
    centred(r, y + 26, "3 LIVES. BREAK EVERY BRICK. DON'T LET THE BALL FALL.", 1.5f, dim);

    if (static_cast<int>(view.seconds * 2.0) % 2 == 0) {   // blinking prompt
        centred(r, 650, "PRESS ENTER OR SPACE TO START", 2.5f, SDL_Color{255, 255, 255, 255});
    }
}
} // namespace

void drawGame(SDL_Renderer* r, const BreakerGame& game, const View& view) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);   // black everywhere, letterbox bars included
    SDL_RenderClear(r);

    const SDL_Color white{235, 235, 235, 255}, dim{130, 130, 150, 255};

    // ---- HUD ------------------------------------------------------------------------
    text(r, 40, 12, "SCORE", 2.0f, white);
    text(r, 40, 32, padded(game.score(), 5), 2.0f, white);
    centred(r, 12, "HI-SCORE", 2.0f, SDL_Color{90, 120, 255, 255});
    centred(r, 32, padded(game.hiScore(), 5), 2.0f, SDL_Color{90, 120, 255, 255});
    {
        const std::string bricks = "BRICKS " + std::to_string(game.bricks().size());
        text(r, kViewWidth - 40 - textWidth(bricks, 2.0f), 22, bricks, 2.0f, dim);
    }
    fill(r, SDL_FRect{0, kPlayTop - 2, kViewWidth, 2}, SDL_Color{70, 70, 90, 255});   // the ceiling

    // ---- playfield ------------------------------------------------------------------------
    game.bricks().forEach([&](const Brick& b) { drawBrick(r, b); });
    game.powerUps().forEach([&](const PowerUp& p) { drawPowerUp(r, p); });
    if (game.state() != State::Lost) drawPaddle(r, game.paddle(), view.seconds);
    game.balls().forEach([&](const Ball& b) { drawBall(r, b); });
    game.debris().forEach([&](const Debris& d) {
        const float t = std::clamp(d.age / kDebrisLife, 0.0f, 1.0f);
        fill(r, SDL_FRect{d.x - 2, d.y - 2, 5, 5}, SDL_Color{d.color.r, d.color.g, d.color.b,
                                                              static_cast<Uint8>(255.0f * (1.0f - t))});
    });
    bool waiting = false;
    game.balls().forEach([&](const Ball& b) { waiting = waiting || b.stuck; });
    if (waiting && game.state() == State::Playing) centred(r, kPaddleY - 70, "SPACE  LAUNCH", 2.0f, dim);

    // ---- bottom: lives, effects, special moves ----------------------------------------
    const float bottom = 694;
    const std::string lives = "LIVES " + std::to_string(game.lives());
    text(r, 40, bottom, lives, 2.0f, white);
    for (int i = 0; i < game.lives() - 1; ++i) {   // spare lives as small paddles
        const SDL_FRect icon{40.0f + textWidth(lives, 2.0f) + 16.0f + i * 40.0f, bottom + 4, 30, 8};
        fill(r, icon, SDL_Color{215, 215, 235, 255});
    }
    {
        std::string effects;
        char buffer[32];
        if (game.paddle().growLeft > 0) {
            std::snprintf(buffer, sizeof buffer, "GROW %.1fs  ", game.paddle().growLeft);
            effects += buffer;
        }
        if (game.slowLeft() > 0) {
            std::snprintf(buffer, sizeof buffer, "SLOW %.1fs  ", game.slowLeft());
            effects += buffer;
        }
        if (game.balls().size() > 1) effects += "BALLS " + std::to_string(game.balls().size());
        if (!effects.empty()) centred(r, bottom + 4, effects, 1.0f, SDL_Color{255, 200, 90, 255});
    }
    {
        const Paddle& p = game.paddle();
        const std::string moves = ability("A+D", "CATCH", p.catchCooldown, p.catchLeft) + "   " +
                                  ability("AA/DD", "DASH", p.dashCooldown);
        text(r, kViewWidth - 40 - textWidth(moves, 1.0f), bottom + 4, moves, 1.0f, dim);
    }

    // ---- F2: pool statistics (Section 1, live) -----------------------------------------
    if (view.showPools) {
        const auto line = [](const char* name, const engine::memory::MemoryStats& s) {
            char buffer[96];
            std::snprintf(buffer, sizeof buffer, "%-9s live %4zu / %4zu  peak %4zu  chunks %zu (+%zu -%zu)", name,
                          s.live, s.capacity, s.peak, s.chunks, s.chunksAllocated - 1, s.chunksReclaimed);
            return std::string(buffer);
        };
        const SDL_FRect panel{kViewWidth - 540, 360, 520, 86};
        fill(r, panel, SDL_Color{10, 10, 30, 220});
        text(r, panel.x + 10, panel.y + 8, "POOL ALLOCATORS (F2)", 1.0f, SDL_Color{255, 220, 120, 255});
        text(r, panel.x + 10, panel.y + 24, line("bricks", game.bricks().stats()), 1.0f, white);
        text(r, panel.x + 10, panel.y + 38, line("balls", game.balls().stats()), 1.0f, white);
        text(r, panel.x + 10, panel.y + 52, line("power-ups", game.powerUps().stats()), 1.0f, white);
        text(r, panel.x + 10, panel.y + 66, line("debris", game.debris().stats()), 1.0f, white);
    }

    // ---- overlays -------------------------------------------------------------------------
    if (view.speed != 1.0) {
        char buffer[24];
        std::snprintf(buffer, sizeof buffer, "SPEED %.1fx", view.speed);
        centred(r, 70, buffer, 1.0f, dim);
    }
    const auto banner = [&](const std::string& title, SDL_Color colour, const std::string& hint) {
        fill(r, SDL_FRect{0, 380, kViewWidth, 140}, SDL_Color{0, 0, 0, 210});
        centred(r, 410, title, 5.0f, colour);
        centred(r, 472, hint, 2.0f, white);
    };
    if (view.title) {
        drawTitle(r, view);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        return;
    }
    if (game.state() == State::Won) banner("YOU WIN", SDL_Color{120, 255, 120, 255}, "R  PLAY AGAIN     ESC  QUIT");
    else if (game.state() == State::Lost) banner("GAME OVER", SDL_Color{230, 60, 60, 255}, "R  PLAY AGAIN     ESC  QUIT");
    else if (view.paused) banner("PAUSED", white, "P  RESUME   R  RESTART   ESC  QUIT");
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

} // namespace breaker
