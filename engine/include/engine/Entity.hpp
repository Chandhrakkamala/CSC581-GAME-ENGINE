#pragma once
#include <SDL3/SDL.h>
namespace engine {
class Entity {
public:
    Entity(float x, float y, float width, float height, SDL_Color color = {255,255,255,255});
    virtual ~Entity() = default;
    virtual void update(float dt);
    virtual void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;
    SDL_FRect bounds() const;
    float x, y, width, height;
    float velocityX = 0, velocityY = 0;
    bool affectedByGravity = false;
    SDL_Color color;
};
}
