#pragma once
#include "Entity.h"

// Generic physics system. Currently handles gravity; designed so more
// forces (friction, wind, etc) could be added later without touching
// the Entity struct itself.
namespace Physics {

    // Sets how strong gravity is (pixels/sec^2, applied to velocityY).
    // Not hard-coded - call this once at startup, or any time to change it.
    void setGravity(float value);

    // Returns the current gravity value.
    float getGravity();

    // Applies gravity to a single entity's vertical velocity.
    // Call once per frame, per entity that should be affected by gravity.
    void applyGravity(Entity &entity, float deltaTime);

}
