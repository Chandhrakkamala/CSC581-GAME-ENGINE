#pragma once
#include "engine/Entity.hpp"

namespace engine::Collision {
struct Manifold {
    bool colliding = false;
    SDL_FRect intersection{0.0f, 0.0f, 0.0f, 0.0f};

    // Unit direction and minimum translation distance that move the first
    // rectangle until it strictly no longer overlaps the second. Boundary
    // contact is permitted because overlaps() uses strict interior overlap.
    SDL_FPoint normal{0.0f, 0.0f};
    float depth = 0.0f;
};

bool overlaps(const SDL_FRect& a, const SDL_FRect& b);
bool overlaps(const Entity& a, const Entity& b);
Manifold manifold(const SDL_FRect& a, const SDL_FRect& b);
Manifold manifold(const Entity& a, const Entity& b);
}
