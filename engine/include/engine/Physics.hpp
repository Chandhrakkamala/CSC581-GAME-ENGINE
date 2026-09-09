#pragma once
#include "engine/Entity.hpp"
#include <vector>
namespace engine::Physics {
void setGravity(float gravity);
float gravity();
void applyGravity(Entity& entity, float dt);
void step(const std::vector<Entity*>& entities, float dt);
}
