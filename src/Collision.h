#pragma once
#include "Entity.h"

// Generic collision detection. Doesn't know or care what the entities
// represent - just checks if their bounding boxes overlap.
namespace Collision {

    // Returns true if entity a and entity b's bounding boxes intersect.
    bool checkCollision(const Entity &a, const Entity &b);

}
