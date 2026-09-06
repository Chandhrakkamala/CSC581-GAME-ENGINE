#include "Collision.h"

namespace Collision {

    bool checkCollision(const Entity &a, const Entity &b) {
        SDL_FRect rectA = a.getRect();
        SDL_FRect rectB = b.getRect();

        // SDL_GetRectIntersectionFloat returns true and fills 'result' if the
        // two rects overlap. We don't need the overlap region itself here,
        // just whether an intersection exists.
        SDL_FRect result;
        return SDL_GetRectIntersectionFloat(&rectA, &rectB, &result);
    }

}
