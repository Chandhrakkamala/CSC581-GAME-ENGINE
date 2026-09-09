#include "engine/Collision.hpp"
#include <algorithm>
#include <array>
#include <cmath>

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

    struct Translation {
        SDL_FPoint normal;
        float distance;
    };

    // Intersection size is not a sufficient separation distance when `a` is
    // entirely contained in `b`. Instead, evaluate every axis-aligned move
    // that places an edge of `a` on the corresponding edge of `b`, then use
    // the shortest one. Because touching is non-overlap, this fully separates
    // `a` after applying normal * depth.
    const std::array<Translation, 4> candidates{{
        {{-1.0f, 0.0f}, (a.x + a.w) - b.x},
        {{1.0f, 0.0f}, (b.x + b.w) - a.x},
        {{0.0f, -1.0f}, (a.y + a.h) - b.y},
        {{0.0f, 1.0f}, (b.y + b.h) - a.y},
    }};

    const auto shortest = std::min_element(candidates.begin(), candidates.end(),
        [](const Translation& leftCandidate, const Translation& rightCandidate) {
            return leftCandidate.distance < rightCandidate.distance;
        });
    result.normal = shortest->normal;
    result.depth = shortest->distance;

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
