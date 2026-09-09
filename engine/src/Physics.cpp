#include "engine/Physics.hpp"
namespace { float gravityValue = 980.0f; }
namespace engine::Physics {
void setGravity(float gravity) { gravityValue = gravity; }
float gravity() { return gravityValue; }
void applyGravity(Entity& entity, float dt) { entity.velocityY += gravityValue * dt; }
void step(const std::vector<Entity*>& entities, float dt) {
    for (Entity* entity : entities) if (entity && entity->affectedByGravity) applyGravity(*entity, dt);
}
}
