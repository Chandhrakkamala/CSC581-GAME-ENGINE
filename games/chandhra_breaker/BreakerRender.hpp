#pragma once
// Brick Breaker drawing. Reads BreakerGame; never changes it. No image files:
// everything is drawn with rectangles and lines.

#include "BreakerGame.hpp"

#include <SDL3/SDL.h>

namespace breaker {

struct View {
    double seconds = 0;     // game time, for animation
    bool paused = false;
    bool showPools = false; // F2: live pool statistics
    double speed = 1.0;     // time scale, shown when not 1x
    bool title = false;     // start screen: how to play, waiting for Enter or Space
};

// Draws one frame in the 1280x720 view (logical presentation set by the caller).
void drawGame(SDL_Renderer* renderer, const BreakerGame& game, const View& view);

} // namespace breaker
