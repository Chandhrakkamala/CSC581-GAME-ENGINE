#include "engine/Entity.hpp"
#include "engine/Scaling.hpp"
namespace engine {
Entity::Entity(float x, float y, float width, float height, SDL_Color color)
    : x(x), y(y), width(width), height(height), color(color) {}
void Entity::update(float dt) { x += velocityX * dt; y += velocityY * dt; }
SDL_FRect Entity::bounds() const { return {x, y, width, height}; }
void Entity::render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const {
    SDL_FRect rect = Scaling::toScreenRect(bounds(), windowWidth, windowHeight);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &rect);
}
}
