#pragma once
#include "engine/Entity.hpp"

namespace engine::Collision {
struct Manifold {
    bool colliding = false;
    SDL_FRect intersection{0.0f, 0.0f, 0.0f, 0.0f};

    // Unit direction that moves the first object out of the second object.
    SDL_FPoint normal{0.0f, 0.0f};
    float depth = 0.0f;
};

bool overlaps(const SDL_FRect& a, const SDL_FRect& b);
bool overlaps(const Entity& a, const Entity& b);
Manifold manifold(const SDL_FRect& a, const SDL_FRect& b);
Manifold manifold(const Entity& a, const Entity& b);
}
