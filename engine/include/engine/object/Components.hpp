#pragma once
#include "engine/object/Scene.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace engine::object {
struct Transform {
    float x = 0, y = 0, width = 0, height = 0;
    SDL_FRect bounds() const { return {x, y, width, height}; }
};
struct Body { float velocityX = 0, velocityY = 0; bool gravity = false; };
struct Renderable { SDL_Color color{255,255,255,255}; bool visible = true; };
struct Collider { bool trigger = false; };
struct NetworkIdentity { std::uint32_t owner = 0; };
struct PreviousTransform { Transform value; };
struct MovementPath {
    float startX = 0, startY = 0, endX = 0, endY = 0;
    std::int64_t periodUs = 1'000'000;
    Transform at(std::int64_t timeUs, float width, float height) const {
        const auto period = std::max<std::int64_t>(2, periodUs);
        const auto phase = ((timeUs % period) + period) % period;
        const double t = static_cast<double>(phase) / period;
        const float fraction = static_cast<float>(t < 0.5 ? t * 2 : (1 - t) * 2);
        return {startX + (endX-startX)*fraction, startY + (endY-startY)*fraction, width, height};
    }
};
inline bool overlaps(const Transform& a, const Transform& b) {
    return a.x < b.x+b.width && a.x+a.width > b.x && a.y < b.y+b.height && a.y+a.height > b.y;
}
struct Camera {
    float x = 0, y = 0;
    void follow(const Transform& target, float worldWidth, float worldHeight, float viewWidth, float viewHeight) {
        x = std::clamp(target.x + target.width/2 - viewWidth/2, 0.0f, std::max(0.0f, worldWidth-viewWidth));
        y = std::clamp(target.y + target.height/2 - viewHeight/2, 0.0f, std::max(0.0f, worldHeight-viewHeight));
    }
    SDL_FRect project(const Transform& t) const { return {t.x-x,t.y-y,t.width,t.height}; }
};
}
