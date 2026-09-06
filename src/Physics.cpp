#include "Physics.h"

namespace {
    // Default gravity strength - purely a starting value, changeable at runtime.
    float g_gravity = 980.0f; // roughly "earth-like" in pixels/sec^2 for a 512-1080px scale window
}

namespace Physics {

    void setGravity(float value) {
        g_gravity = value;
    }

    float getGravity() {
        return g_gravity;
    }

    void applyGravity(Entity &entity, float deltaTime) {
        entity.velocityY += g_gravity * deltaTime;
    }

}
