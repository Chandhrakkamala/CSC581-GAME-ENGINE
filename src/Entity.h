#pragma once
#include <SDL3/SDL.h>

// A generic game object. The engine doesn't care what this represents
// (player, enemy, platform, etc) - it only knows position, size, velocity,
// and how to draw it.
struct Entity {
    float x = 0.0f;
    float y = 0.0f;
    float width = 64.0f;
    float height = 64.0f;

    float velocityX = 0.0f;
    float velocityY = 0.0f;

    SDL_Texture *texture = nullptr;

    // Returns the entity's bounding box at pixel size (position + width/height).
    SDL_FRect getRect() const {
        return SDL_FRect{ x, y, width, height };
    }
};

// Moves the entity based on its current velocity. Call once per frame.
inline void UpdateEntityPosition(Entity &entity, float deltaTime) {
    entity.x += entity.velocityX * deltaTime;
    entity.y += entity.velocityY * deltaTime;
}

// Draws the entity's texture to the full width/height of its bounding box.
// scale multiplies the drawn size only (position stays the same) - used by
// the scaling system (Task 6) to switch between pixel-based and
// percentage-based rendering without changing the entity's real position.
inline void RenderEntity(SDL_Renderer *renderer, const Entity &entity, float scale = 1.0f) {
    if (!entity.texture) {
        return;
    }
    SDL_FRect dst = {
        entity.x,
        entity.y,
        entity.width * scale,
        entity.height * scale
    };
    SDL_RenderTexture(renderer, entity.texture, nullptr, &dst);
}
