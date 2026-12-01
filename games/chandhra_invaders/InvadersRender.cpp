#include "InvadersRender.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace invaders {

namespace {
constexpr float kGlyph = 8.0f;   // SDL_RenderDebugText glyphs are 8x8

void fill(SDL_Renderer* r, const SDL_FRect& rect, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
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

void ring(SDL_Renderer* r, float cx, float cy, float rx, float ry, SDL_Color c) {
    constexpr int kSegments = 40;
    SDL_FPoint points[kSegments + 1];
    for (int i = 0; i <= kSegments; ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / kSegments;
        points[i] = {cx + std::cos(a) * rx, cy + std::sin(a) * ry};
    }
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderLines(r, points, kSegments + 1);
}

std::string padded(int value, int digits) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%0*d", digits, value);
    return buffer;
}

std::string ability(const char* keys, const char* name, float cooldown, float active = 0) {
    char buffer[64];
    if (active > 0) std::snprintf(buffer, sizeof buffer, "%s %s ON", keys, name);
    else if (cooldown > 0) std::snprintf(buffer, sizeof buffer, "%s %s %.1fs", keys, name, cooldown);
    else std::snprintf(buffer, sizeof buffer, "%s %s READY", keys, name);
    return buffer;
}

void drawExplosion(SDL_Renderer* r, const Explosion& e) {
    const float t = std::clamp(e.age / kExplosionTime, 0.0f, 1.0f);
    const auto alpha = static_cast<Uint8>(255.0f * (1.0f - t));
    SDL_SetRenderDrawColor(r, e.color.r, e.color.g, e.color.b, alpha);
    const float inner = e.size * 0.15f * t, outer = e.size * (0.3f + 0.7f * t) * 0.5f;
    for (int i = 0; i < 10; ++i) {   // a burst of rays
        const float a = 6.2831853f * static_cast<float>(i) / 10.0f + 0.3f;
        SDL_RenderLine(r, e.x + std::cos(a) * inner, e.y + std::sin(a) * inner, e.x + std::cos(a) * outer,
                       e.y + std::sin(a) * outer);
    }
    const float core = e.size * 0.18f * (1.0f - t);
    fill(r, SDL_FRect{e.x - core * 0.5f, e.y - core * 0.5f, core, core}, SDL_Color{255, 255, 255, alpha});
}
// The start screen: how to play, the keys and chords, and what each alien is worth.
void drawTitle(SDL_Renderer* r, const Sprites& sprites, const View& view, int windowWidth, int windowHeight) {
    const SDL_Color white{235, 235, 235, 255}, dim{150, 150, 170, 255}, gold{255, 220, 120, 255},
                    cyan{110, 235, 255, 255};
    fill(r, SDL_FRect{0, 0, kViewWidth, kViewHeight}, SDL_Color{0, 0, 0, 235});
    centred(r, 40, "SPACE INVADERS", 5.0f, SDL_Color{120, 255, 120, 255});
    centred(r, 92, "NYX VS THE BIGFELLAS", 2.0f, dim);

    // What each alien row is worth, with the sprite in its row colour.
    const float tableX = 440;
    const int rows[] = {0, 1, 3};   // one of each tint
    for (int i = 0; i < 3; ++i) {
        const float y = 130.0f + i * 44.0f;
        const SDL_FRect box{tableX, y, 40, 36};
        if (sprites.bigfella.loaded()) {
            sprites.bigfella.draw(r, box, 0, false, kRowTint[rows[i]], windowWidth, windowHeight);
            sprites.bigfella.draw(r, box, 0, false,
                                  SDL_Color{kRowTint[rows[i]].r, kRowTint[rows[i]].g, kRowTint[rows[i]].b, 150},
                                  windowWidth, windowHeight, true);
        } else {
            fill(r, box, kRowTint[rows[i]]);
        }
        text(r, tableX + 60, y + 12, "= " + std::to_string(kRowPoints[rows[i]]) + " POINTS", 2.0f, white);
    }

    // Keys.
    const float left = 250, keys = 450;
    float y = 278;
    const auto row = [&](const std::string& what, const std::string& key, SDL_Color colour) {
        text(r, left, y, what, 2.0f, dim);
        text(r, keys, y, key, 2.0f, colour);
        y += 26;
    };
    text(r, left, y, "CONTROLS", 2.0f, gold);
    y += 30;
    row("MOVE", "A / D   OR   LEFT / RIGHT", white);
    row("FIRE", "SPACE   (ONE SHOT AT A TIME)", white);
    y += 8;
    text(r, left, y, "SPECIAL MOVES  (PRESS TOGETHER / DOUBLE TAP)", 2.0f, gold);
    y += 30;
    row("SHIELD", "A + D          BLOCKS SHOTS FOR 2 S  (CHORD)", cyan);
    row("SPREAD", "A + D + SPACE  3 SHOTS IN A FAN      (CHORD)", cyan);
    row("DASH LEFT", "A, A           JUMP LEFT             (SEQUENCE)", cyan);
    row("DASH RIGHT", "D, D           JUMP RIGHT            (SEQUENCE)", cyan);
    y += 8;
    centred(r, y, "P PAUSE   R RESTART   ESC QUIT", 1.5f, dim);
    centred(r, y + 26, "3 LIVES. DESTROY EVERY ALIEN BEFORE THEY REACH YOU.", 1.5f, dim);

    // Blinking prompt.
    if (static_cast<int>(view.seconds * 2.0) % 2 == 0) {
        centred(r, 650, "PRESS ENTER OR SPACE TO START", 2.5f, SDL_Color{255, 255, 255, 255});
    }
}
} // namespace

void drawGame(SDL_Renderer* r, const InvadersGame& game, const Sprites& sprites, const View& view,
              int windowWidth, int windowHeight) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    // Black everywhere, including the letterbox bars.
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);

    const SDL_Color white{235, 235, 235, 255}, dim{130, 130, 150, 255}, red{230, 40, 40, 255};

    // ---- HUD ------------------------------------------------------------------------
    text(r, 40, 12, "SCORE", 2.0f, white);
    text(r, 40, 32, padded(game.score(), 5), 2.0f, white);
    centred(r, 12, "HI-SCORE", 2.0f, SDL_Color{90, 120, 255, 255});
    centred(r, 32, padded(game.hiScore(), 5), 2.0f, SDL_Color{90, 120, 255, 255});
    {
        const std::string aliens = "ALIENS " + std::to_string(game.aliens().size());
        text(r, kViewWidth - 40 - textWidth(aliens, 2.0f), 22, aliens, 2.0f, dim);
    }

    // ---- bunkers ----------------------------------------------------------------------
    game.blocks().forEach([&](const BunkerBlock& b) { fill(r, b.box(), red); });

    // ---- aliens (Bigfella, tinted per row, stepping frames like the original) -------
    game.aliens().forEach([&](const Alien& a) {
        const SDL_Color tint = kRowTint[a.row];
        if (sprites.bigfella.loaded()) {
            const int frame = game.formationFrame() + a.column;
            sprites.bigfella.draw(r, a.box(), frame, false, tint, windowWidth, windowHeight);
            // The sheet is mostly dark purple: a second, additive pass makes the
            // row colour glow on the black background.
            sprites.bigfella.draw(r, a.box(), frame, false, SDL_Color{tint.r, tint.g, tint.b, 150}, windowWidth,
                                  windowHeight, /*additive*/ true);
        } else {
            fill(r, a.box(), tint);
        }
    });

    // ---- player (Nyx, the cat) ----------------------------------------------------------
    const Player& p = game.player();
    const SDL_FRect me = p.box();
    if (game.state() != State::Lost) {
        const int frame = static_cast<int>(view.seconds * 10.0);
        if (p.dashTrail > 0 && sprites.cat.loaded()) {   // afterimage where the dash started
            const auto a = static_cast<Uint8>(200.0f * p.dashTrail / 0.18f);
            const SDL_FRect from{p.dashFromX, kPlayerY, kPlayerWidth, kPlayerHeight};
            sprites.cat.draw(r, from, frame, p.facingLeft, SDL_Color{120, 200, 255, a}, windowWidth, windowHeight);
        }
        const bool blink = p.grace > 0 && p.shieldLeft <= 0 && static_cast<int>(view.seconds * 12.0) % 2 == 0;
        const SDL_Color tint{255, 255, 255, static_cast<Uint8>(blink ? 70 : 255)};
        if (sprites.cat.loaded()) sprites.cat.draw(r, me, frame, p.facingLeft, tint, windowWidth, windowHeight);
        else fill(r, me, SDL_Color{80, 230, 255, tint.a});
        if (p.shieldLeft > 0) {   // A + D: a pulsing bubble
            const float pulse = 1.0f + 0.06f * std::sin(static_cast<float>(view.seconds) * 18.0f);
            const float cx = me.x + me.w * 0.5f, cy = me.y + me.h * 0.5f;
            ring(r, cx, cy, (me.w * 0.5f + 14) * pulse, (me.h * 0.5f + 12) * pulse, SDL_Color{120, 200, 255, 230});
            ring(r, cx, cy, (me.w * 0.5f + 10) * pulse, (me.h * 0.5f + 8) * pulse, SDL_Color{120, 200, 255, 110});
        }
    }

    // ---- bullets ------------------------------------------------------------------------
    game.bullets().forEach([&](const Bullet& b) {
        if (b.owner == Owner::Player) {
            fill(r, b.box(), SDL_Color{255, 255, 255, 255});
        } else {   // alien shots: a little zig-zag
            const SDL_FRect box = b.box();
            const float wiggle = (static_cast<int>(box.y / 6) % 2 == 0) ? -2.0f : 2.0f;
            fill(r, SDL_FRect{box.x + wiggle, box.y, box.w, box.h * 0.5f}, SDL_Color{255, 230, 80, 255});
            fill(r, SDL_FRect{box.x - wiggle, box.y + box.h * 0.5f, box.w, box.h * 0.5f}, SDL_Color{255, 230, 80, 255});
        }
    });
    game.explosions().forEach([&](const Explosion& e) { drawExplosion(r, e); });

    // ---- ground, lives, special moves -------------------------------------------------
    fill(r, SDL_FRect{0, kGroundY, kViewWidth, 3}, red);
    const std::string lives = "LIVES " + std::to_string(game.lives());
    text(r, 40, kGroundY + 10, lives, 2.0f, white);
    for (int i = 0; i < game.lives() - 1; ++i) {   // spare lives as small cats, like the original's cannons
        const SDL_FRect icon{40.0f + textWidth(lives, 2.0f) + 16.0f + i * 34.0f, kGroundY + 5, 26, 24};
        if (sprites.cat.loaded()) sprites.cat.draw(r, icon, 0, false, SDL_Color{255, 255, 255, 255}, windowWidth, windowHeight);
        else fill(r, icon, SDL_Color{80, 230, 255, 255});
    }
    {
        const std::string moves = ability("A+D", "SHIELD", p.shieldCooldown, p.shieldLeft) + "   " +
                                  ability("A+D+SPACE", "SPREAD", p.spreadCooldown) + "   " +
                                  ability("AA/DD", "DASH", p.dashCooldown);
        text(r, kViewWidth - 40 - textWidth(moves, 1.0f), kGroundY + 14, moves, 1.0f, dim);
    }

    // ---- F2: pool statistics (Section 1, live) -----------------------------------------
    if (view.showPools) {
        const auto line = [](const char* name, const engine::memory::MemoryStats& s) {
            char buffer[96];
            std::snprintf(buffer, sizeof buffer, "%-10s live %3zu / %3zu  peak %3zu  chunks %zu (+%zu -%zu)", name,
                          s.live, s.capacity, s.peak, s.chunks, s.chunksAllocated - 1, s.chunksReclaimed);
            return std::string(buffer);
        };
        const SDL_FRect panel{kViewWidth - 520, 60, 500, 86};
        fill(r, panel, SDL_Color{10, 10, 30, 220});
        text(r, panel.x + 10, panel.y + 8, "POOL ALLOCATORS (F2)", 1.0f, SDL_Color{255, 220, 120, 255});
        text(r, panel.x + 10, panel.y + 24, line("aliens", game.aliens().stats()), 1.0f, white);
        text(r, panel.x + 10, panel.y + 38, line("bullets", game.bullets().stats()), 1.0f, white);
        text(r, panel.x + 10, panel.y + 52, line("blocks", game.blocks().stats()), 1.0f, white);
        text(r, panel.x + 10, panel.y + 66, line("explosions", game.explosions().stats()), 1.0f, white);
    }

    // ---- overlays -------------------------------------------------------------------------
    if (view.speed != 1.0) {
        char buffer[24];
        std::snprintf(buffer, sizeof buffer, "SPEED %.1fx", view.speed);
        centred(r, 60, buffer, 1.0f, dim);
    }
    const auto banner = [&](const std::string& title, SDL_Color colour, const std::string& hint) {
        fill(r, SDL_FRect{0, 280, kViewWidth, 140}, SDL_Color{0, 0, 0, 200});
        centred(r, 310, title, 5.0f, colour);
        centred(r, 372, hint, 2.0f, white);
    };
    if (view.title) {
        drawTitle(r, sprites, view, windowWidth, windowHeight);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        return;
    }
    if (game.state() == State::Won) banner("YOU WIN", SDL_Color{120, 255, 120, 255}, "R  PLAY AGAIN     ESC  QUIT");
    else if (game.state() == State::Lost) banner("GAME OVER", red, "R  PLAY AGAIN     ESC  QUIT");
    else if (view.paused) banner("PAUSED", white, "P  RESUME   R  RESTART   ESC  QUIT");
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

} // namespace invaders
