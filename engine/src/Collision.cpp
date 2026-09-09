#include "engine/Collision.hpp"
namespace engine::Collision {
bool overlaps(const Entity& a, const Entity& b) {
    const SDL_FRect x = a.bounds(), y = b.bounds();
    return x.x < y.x + y.w && x.x + x.w > y.x && x.y < y.y + y.h && x.y + x.h > y.y;
}
}
