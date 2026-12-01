#pragma once
// Space Invaders drawing. Reads InvadersGame; never changes it.

#include "InvadersGame.hpp"

#include "InvadersSprite.hpp"

#include <SDL3/SDL.h>

namespace invaders {

// Frames per sheet (one row of 128x128 frames each).
inline constexpr int kCatFrames = 8;          // darkworld_enemy_nyx_idle.png: the player
inline constexpr int kBigfellaFrames = 3;     // darkworld_enemy_bigfella_idle.png: the aliens
inline constexpr const char* kCatSheet = "darkworld_enemy_nyx_idle.png";
inline constexpr const char* kBigfellaSheet = "darkworld_enemy_bigfella_idle.png";

struct Sprites {
    SpriteSheet cat;
    SpriteSheet bigfella;
};

struct View {
    double seconds = 0;     // game time, for animation
    bool paused = false;
    bool showPools = false; // F2: live pool statistics
    double speed = 1.0;     // time scale, shown when not 1x
    bool title = false;     // start screen: how to play, waiting for Enter or Space
};

// Draws one frame in the 1280x720 view (logical presentation set by the caller).
void drawGame(SDL_Renderer* renderer, const InvadersGame& game, const Sprites& sprites, const View& view,
              int windowWidth, int windowHeight);

} // namespace invaders
