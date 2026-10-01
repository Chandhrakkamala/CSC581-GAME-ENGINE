#pragma once
// Drawing for Vampire Survivors (client only): survivors and bats are sprite
// sheets from the CSC481 sprite selector, in the assets folder next to the
// executable. Each sheet is one row of equal square frames (an idle loop).
//   darkworld_enemy_nyx_idle.png       survivors (every player), 8 frames
//   darkworld_enemy_bigfella_idle.png  the two bats, 3 frames
// If an image is missing, that entity is drawn as a plain rectangle so the
// game still runs, and a warning is printed.
#include "engine/Entity.hpp"
#include "engine/Scaling.hpp"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <algorithm>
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

class SurvivorEntity : public engine::Entity {
public:
    SurvivorEntity(float startX, float startY, float w, float h, SDL_Color fallback)
        : Entity(startX, startY, w, h, fallback) {}

    const Sprite* sprite = nullptr;
    int frame = 0;  // animation frame, chosen by the client from game time
    float hopOffset = 0.0f;
    float facingX = 0.0f;
    float facingY = -1.0f;
    bool caught = false;  // caught by a bat: tinted red, standing still

    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const override {
        const SDL_FRect box{x, y - hopOffset, width, height};
        if (!sprite || !sprite->texture) {
            drawWorldRect(renderer, box, caught ? SDL_Color{210, 20, 20, 255} : color, windowWidth, windowHeight);
            return;
        }
        const SDL_Color tint = caught ? SDL_Color{255, 40, 40, 255} : SDL_Color{255, 255, 255, 255};
        sprite->draw(renderer, box, frame, facingX < 0.0f, tint, windowWidth, windowHeight);
    }
};

class VampireBatEntity : public engine::Entity {
public:
    VampireBatEntity(float startX, float startY, float w, float h, SDL_Color fallback, float phaseSeed)
        : Entity(startX, startY, w, h, fallback), animTime(phaseSeed) {}

    const Sprite* sprite = nullptr;

    // Animation only (game time); the position comes from the network.
    void advanceWings(float dt) { animTime += dt; }

    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const override {
        const SDL_FRect box{x, y, width, height};
        if (!sprite || !sprite->texture) {
            drawWorldRect(renderer, box, color, windowWidth, windowHeight);
            return;
        }
        const int frame = static_cast<int>(animTime * kBigfellaFramesPerSecond);
        sprite->draw(renderer, box, frame, velocityX < 0.0f, SDL_Color{255, 255, 255, 255}, windowWidth, windowHeight);
    }

private:
    float animTime;
};

} // namespace vampire
