#include "engine/Collision.hpp"
#include <algorithm>

namespace engine::Collision {
Manifold manifold(const SDL_FRect& a, const SDL_FRect& b) {
    Manifold result;
    if (a.w <= 0.0f || a.h <= 0.0f || b.w <= 0.0f || b.h <= 0.0f) return result;

    const float left = std::max(a.x, b.x);
    const float right = std::min(a.x + a.w, b.x + b.w);
    const float top = std::max(a.y, b.y);
    const float bottom = std::min(a.y + a.h, b.y + b.h);
    if (left >= right || top >= bottom) return result;

    result.colliding = true;
    result.intersection = {left, top, right - left, bottom - top};

    const float aCenterX = a.x + a.w * 0.5f;
    const float aCenterY = a.y + a.h * 0.5f;
    const float bCenterX = b.x + b.w * 0.5f;
    const float bCenterY = b.y + b.h * 0.5f;

    if (result.intersection.w < result.intersection.h) {
        result.depth = result.intersection.w;
        result.normal.x = aCenterX < bCenterX ? -1.0f : 1.0f;
    } else {
        result.depth = result.intersection.h;
        result.normal.y = aCenterY < bCenterY ? -1.0f : 1.0f;
    }

    return result;
}

Manifold manifold(const Entity& a, const Entity& b) {
    return manifold(a.bounds(), b.bounds());
}

bool overlaps(const SDL_FRect& a, const SDL_FRect& b) {
    return manifold(a, b).colliding;
}

bool overlaps(const Entity& a, const Entity& b) {
    return overlaps(a.bounds(), b.bounds());
}
}
