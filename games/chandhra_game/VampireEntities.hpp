#pragma once
// Drawing for Vampire Survivors (client only): survivors and bats are sprite
// sheets from the CSC481 sprite selector, in the assets folder next to the
// executable. Each sheet is one row of equal square frames (an idle loop).
//   darkworld_enemy_nyx_idle.png       survivors (every player), 8 frames
//   darkworld_enemy_bigfella_idle.png  the two bats, 3 frames
// If an image is missing, that object is drawn as a plain rectangle so the
// game still runs, and a warning is printed.
//
// Milestone 3: sprites are chosen by the game's SpriteVisual component, so
// any object with one is drawn this way; all rectangles passed in here are
// already projected by the camera (view space, 1920 x 1080 logical).
#include "VampireWorld.hpp"
#include "engine/Scaling.hpp"
#include "engine/object/Components.hpp"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace vampire {

constexpr const char* kNyxSheet = "darkworld_enemy_nyx_idle.png";
constexpr const char* kBigfellaSheet = "darkworld_enemy_bigfella_idle.png";
constexpr int kNyxFrames = 8;
constexpr int kBigfellaFrames = 3;
constexpr float kNyxFramesPerSecond = 8.0f;       // animation speed, in game time
constexpr float kBigfellaFramesPerSecond = 5.0f;

inline void drawWorldRect(SDL_Renderer* renderer, const SDL_FRect& worldRect, SDL_Color color,
                          int windowWidth, int windowHeight) {
    const SDL_FRect screenRect = engine::Scaling::toScreenRect(worldRect, windowWidth, windowHeight);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &screenRect);
}

// A sprite sheet: one row of equal frames. The frames have empty transparent
// space around the character, so on load the sheet is trimmed to the
// smallest box that holds the character in EVERY frame (the same box for all
// frames, so the animation does not wobble).
struct Sprite {
    SDL_Texture* texture = nullptr;  // owned by the renderer: freed with it
    int frames = 1;
    float frameWidth = 0.0f;
    SDL_FRect content{};             // trimmed area, relative to a frame

    bool load(SDL_Renderer* renderer, const std::string& fileName, int frameCount) {
        const char* base = SDL_GetBasePath();  // folder of the executable
        const std::string path = std::string(base ? base : "") + "assets/" + fileName;
        SDL_Surface* loaded = IMG_Load(path.c_str());
        if (!loaded) {
            std::cerr << "[vampire] Could not load " << path << ": " << SDL_GetError()
                      << "\n          Drawing a plain rectangle instead.\n";
            return false;
        }
        SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);  // bytes: R, G, B, A
        SDL_DestroySurface(loaded);
        if (!rgba) return false;

        frames = std::max(1, frameCount);
        frameWidth = static_cast<float>(rgba->w) / static_cast<float>(frames);
        content = findContent(rgba);

        texture = SDL_CreateTextureFromSurface(renderer, rgba);
        SDL_DestroySurface(rgba);
        if (!texture) return false;
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);  // keep pixel art crisp
        return true;
    }

    // Draws one frame inside `worldBox`, keeping the character's proportions
    // (centered horizontally, standing on the bottom of the box).
    void draw(SDL_Renderer* renderer, const SDL_FRect& worldBox, int frame, bool flip, SDL_Color tint,
              int windowWidth, int windowHeight) const {
        const float scale = std::min(worldBox.w / content.w, worldBox.h / content.h);
        const float w = content.w * scale;
        const float h = content.h * scale;
        const SDL_FRect world{worldBox.x + (worldBox.w - w) * 0.5f, worldBox.y + worldBox.h - h, w, h};
        const SDL_FRect screen = engine::Scaling::toScreenRect(world, windowWidth, windowHeight);
        const SDL_FRect source{frameWidth * static_cast<float>(frame % frames) + content.x, content.y, content.w,
                               content.h};
        SDL_SetTextureColorMod(texture, tint.r, tint.g, tint.b);
        SDL_RenderTextureRotated(renderer, texture, &source, &screen, 0.0, nullptr,
                                 flip ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
    }

private:
    // Smallest box (relative to one frame) containing every visible pixel of
    // every frame.
    SDL_FRect findContent(SDL_Surface* rgba) const {
        const int fw = static_cast<int>(frameWidth);
        int minX = fw, minY = rgba->h, maxX = -1, maxY = -1;
        SDL_LockSurface(rgba);
        const auto* pixels = static_cast<const Uint8*>(rgba->pixels);
        for (int y = 0; y < rgba->h; ++y) {
            for (int x = 0; x < rgba->w; ++x) {
                if (pixels[y * rgba->pitch + x * 4 + 3] == 0) continue;  // fully transparent
                const int fx = x % fw;
                minX = std::min(minX, fx);
                maxX = std::max(maxX, fx);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
        SDL_UnlockSurface(rgba);
        if (maxX < 0) return SDL_FRect{0.0f, 0.0f, frameWidth, static_cast<float>(rgba->h)};  // empty image
        return SDL_FRect{static_cast<float>(minX), static_cast<float>(minY), static_cast<float>(maxX - minX + 1),
                         static_cast<float>(maxY - minY + 1)};
    }
};

// Draws an object that carries a SpriteVisual component, at `view` (its
// Transform already projected by the camera). Survivors use their Survivor
// component for facing, hop height and the post-respawn blink; bats face the
// way they fly. Without a texture the object is drawn as its colour.
inline void drawSpriteObject(SDL_Renderer* renderer, const engine::object::Scene& scene, ObjectId id,
                             const SDL_FRect& view, const Sprite& survivorSheet, const Sprite& batSheet,
                             int64_t gameTimeMs, int windowWidth, int windowHeight) {
    const auto& visual = scene.get<SpriteVisual>(id);
    const auto* colour = scene.find<engine::object::Renderable>(id);
    const SDL_Color fallback = colour ? colour->color : SDL_Color{255, 255, 255, 255};
    const double seconds = static_cast<double>(gameTimeMs) / 1000.0 + visual.seed;

    if (visual.sheet == SpriteSheet::Bat) {
        const auto* body = scene.find<engine::object::Body>(id);
        const bool flip = body && body->velocityX < 0.0f;
        if (!batSheet.texture) { drawWorldRect(renderer, view, fallback, windowWidth, windowHeight); return; }
        batSheet.draw(renderer, view, static_cast<int>(seconds * kBigfellaFramesPerSecond), flip,
                      SDL_Color{255, 255, 255, 255}, windowWidth, windowHeight);
        return;
    }

    if (visual.sheet == SpriteSheet::Guide) {
        // The night director's guide: a shadow of the player themselves, drawn with
        // the survivor sprite in black. It floats next to the player and asks them
        // to move with a speech bubble.
        const float bob = 7.0f * static_cast<float>(std::sin(seconds * 3.0));
        const SDL_FRect box{view.x, view.y + bob, view.w, view.h};
        drawWorldRect(renderer, SDL_FRect{view.x + 8, view.y + view.h - 4, view.w - 16, 6}, SDL_Color{0, 0, 0, 60},
                      windowWidth, windowHeight);                                   // shadow on the ground
        const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(seconds * 4.0));
        const float glow = 6.0f + 6.0f * pulse;
        drawWorldRect(renderer, SDL_FRect{box.x - glow, box.y - glow, box.w + 2 * glow, box.h + 2 * glow},
                      SDL_Color{120, 60, 200, static_cast<Uint8>(22 + 24 * pulse)}, windowWidth, windowHeight);
        // Face the local player (the guide stands to their right unless there is no room).
        const bool faceLeft = [&] {
            const auto* me = scene.find<engine::object::Transform>(kLocalPlayer);
            const auto* self = scene.find<engine::object::Transform>(id);
            return me && self && self->x > me->x;
        }();
        if (survivorSheet.texture) {
            SDL_SetTextureAlphaMod(survivorSheet.texture, 235);
            survivorSheet.draw(renderer, box, static_cast<int>(seconds * kNyxFramesPerSecond), faceLeft,
                               SDL_Color{8, 8, 14, 255}, windowWidth, windowHeight);   // black
            SDL_SetTextureAlphaMod(survivorSheet.texture, 255);
        } else {
            drawWorldRect(renderer, box, SDL_Color{8, 8, 14, 235}, windowWidth, windowHeight);
        }
        // Speech bubble above the head.
        const SDL_FRect bubble{view.x + view.w * 0.5f - 70.0f, box.y - 58.0f, 140.0f, 40.0f};
        drawWorldRect(renderer, SDL_FRect{bubble.x - 3, bubble.y - 3, bubble.w + 6, bubble.h + 6}, SDL_Color{40, 30, 20, 230},
                      windowWidth, windowHeight);
        drawWorldRect(renderer, bubble, SDL_Color{255, 250, 235, 245}, windowWidth, windowHeight);
        drawWorldRect(renderer, SDL_FRect{bubble.x + bubble.w * 0.5f - 6, bubble.y + bubble.h, 12, 8},
                      SDL_Color{255, 250, 235, 245}, windowWidth, windowHeight);   // the tail
        const SDL_FRect screen = engine::Scaling::toScreenRect(bubble, windowWidth, windowHeight);
        const float scale = screen.h / 18.0f;   // the debug font is 8 px tall
        const char* text = "MOVE!";
        const float textW = 8.0f * 5.0f * scale;
        SDL_SetRenderScale(renderer, scale, scale);
        SDL_SetRenderDrawColor(renderer, 120, 30, 30, 255);
        SDL_RenderDebugText(renderer, (screen.x + (screen.w - textW) * 0.5f) / scale,
                            (screen.y + (screen.h - 8.0f * scale) * 0.5f) / scale, text);
        SDL_SetRenderScale(renderer, 1.0f, 1.0f);
        return;
    }

    const auto& s = scene.get<Survivor>(id);
    // Top-down view: show the hop as a modest lift so the sprite stays near its shadow.
    const float lift = s.hop * 0.35f;
    const SDL_FRect box{view.x, view.y - lift, view.w, view.h};
    // A survivor who just respawned flickers see-through while the bats ignore them.
    const bool blinkOff = s.graceSeconds > 0.0 && (gameTimeMs / 120) % 2 == 0;
    if (s.hop > 0.0f) {  // shadow on the ground while hopping
        drawWorldRect(renderer, SDL_FRect{view.x + 10, view.y + view.h - 8, view.w - 20, 8},
                      SDL_Color{0, 0, 0, 90}, windowWidth, windowHeight);
    }
    if (!survivorSheet.texture) {
        SDL_Color c = fallback;
        if (blinkOff) c.a = 90;
        drawWorldRect(renderer, box, c, windowWidth, windowHeight);
        return;
    }
    const int frame = s.paused ? 0 : static_cast<int>(seconds * kNyxFramesPerSecond);
    // The player's colour tints the sprite lightly so players can be told apart.
    const SDL_Color tint{static_cast<Uint8>(155 + fallback.r * 100 / 255), static_cast<Uint8>(155 + fallback.g * 100 / 255),
                         static_cast<Uint8>(155 + fallback.b * 100 / 255), 255};
    SDL_SetTextureAlphaMod(survivorSheet.texture, blinkOff ? 90 : 255);
    survivorSheet.draw(renderer, box, frame, s.facingX < 0.0f, tint, windowWidth, windowHeight);
    SDL_SetTextureAlphaMod(survivorSheet.texture, 255);
}

// Draws a platform: its colour plus a simple pattern (the Texture component).
// Every mark is a thin rectangle relative to the platform, so the pattern moves
// with it and is clipped to its box. `view` is already projected by the camera.
inline void drawPatterned(SDL_Renderer* renderer, const SDL_FRect& view, SDL_Color c, Pattern pattern,
                          int windowWidth, int windowHeight) {
    auto shade = [&](int d) {
        return SDL_Color{static_cast<Uint8>(std::clamp(c.r + d, 0, 255)), static_cast<Uint8>(std::clamp(c.g + d, 0, 255)),
                         static_cast<Uint8>(std::clamp(c.b + d, 0, 255)), 255};
    };
    const SDL_Color dark = shade(-35), light = shade(30);
    auto mark = [&](float x, float y, float w, float h, SDL_Color col) {  // clipped to the platform
        const float x0 = std::max(view.x, view.x + x), y0 = std::max(view.y, view.y + y);
        const float x1 = std::min(view.x + view.w, view.x + x + w), y1 = std::min(view.y + view.h, view.y + y + h);
        if (x1 > x0 && y1 > y0) drawWorldRect(renderer, {x0, y0, x1 - x0, y1 - y0}, col, windowWidth, windowHeight);
    };
    auto grid = [&](float cellW, float cellH, bool offsetRows) {  // mortar lines
        for (float y = cellH; y < view.h; y += cellH) mark(0, y - 1, view.w, 2, dark);
        int row = 0;
        for (float y = 0; y < view.h; y += cellH, ++row)
            for (float x = (offsetRows && row % 2) ? cellW / 2 : cellW; x < view.w; x += cellW)
                mark(x - 1, y, 2, cellH, dark);
    };

    drawWorldRect(renderer, view, c, windowWidth, windowHeight);
    switch (pattern) {
    case Pattern::Tombstone:  // a carved cross
        mark(view.w * 0.44f, view.h * 0.18f, view.w * 0.12f, view.h * 0.42f, dark);
        mark(view.w * 0.28f, view.h * 0.30f, view.w * 0.44f, view.h * 0.10f, dark);
        break;
    case Pattern::Brick: grid(32, 16, true); break;
    case Pattern::Blocks:  // stone blocks and a dark doorway
        grid(45, 45, false);
        mark(view.w * 0.35f, view.h * 0.55f, view.w * 0.30f, view.h * 0.45f, shade(-70));
        break;
    case Pattern::Planks:  // wooden boards (sliding block)
        for (float x = 20; x < view.w; x += 20) mark(x - 1, 0, 2, view.h, dark);
        break;
    case Pattern::Tiles:  // checkerboard
        for (int iy = 0; iy * 35 < view.h; ++iy)
            for (int ix = 0; ix * 35 < view.w; ++ix)
                if ((ix + iy) % 2) mark(ix * 35.0f, iy * 35.0f, 35, 35, dark);
        break;
    case Pattern::Plain: break;
    }
    mark(0, 0, view.w, std::min(6.0f, view.h * 0.15f), light);  // lit top edge for depth
}

// Draws the spinning stick: a thick bar from the pivot to the tip, and a post
// at the pivot. Points are in world space; `cameraX/Y` is the camera offset.
inline void drawStick(SDL_Renderer* renderer, const SpinningStick& stick, SDL_Color colour, float cameraX,
                      float cameraY, int windowWidth, int windowHeight) {
    const SDL_FPoint end = stick.tip();
    const float dx = end.x - stick.pivotX, dy = end.y - stick.pivotY, len = std::hypot(dx, dy);
    if (len <= 0.0f) return;
    const float nx = -dy / len * stick.thickness * 0.5f, ny = dx / len * stick.thickness * 0.5f;
    auto screen = [&](float wx, float wy) {
        return engine::Scaling::toScreenPoint(SDL_FPoint{wx - cameraX, wy - cameraY}, windowWidth, windowHeight);
    };
    const SDL_FColor c{colour.r / 255.0f, colour.g / 255.0f, colour.b / 255.0f, 1.0f};
    SDL_Vertex v[4];
    const SDL_FPoint corners[4] = {screen(stick.pivotX + nx, stick.pivotY + ny), screen(end.x + nx, end.y + ny),
                                   screen(end.x - nx, end.y - ny), screen(stick.pivotX - nx, stick.pivotY - ny)};
    for (int i = 0; i < 4; ++i) v[i] = SDL_Vertex{corners[i], c, SDL_FPoint{0, 0}};
    const int indices[6] = {0, 1, 2, 0, 2, 3};
    SDL_RenderGeometry(renderer, nullptr, v, 4, indices, 6);
    // The post it turns on.
    drawWorldRect(renderer, {stick.pivotX - cameraX - 18, stick.pivotY - cameraY - 18, 36, 36},
                  SDL_Color{40, 34, 38, 255}, windowWidth, windowHeight);
}

} // namespace vampire
