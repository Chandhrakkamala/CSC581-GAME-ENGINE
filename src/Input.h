#pragma once
#include <SDL3/SDL.h>

// Wraps SDL_GetKeyboardState so the rest of the engine never has to
// touch raw SDL input calls directly. Call Input::update() once per
// frame (usually right after polling events), then query keys with
// Input::isKeyPressed(...).
namespace Input {

    // Refreshes the internal keyboard snapshot. Call once per game loop iteration.
    void update();

    // Returns true if the given key is currently held down.
    // Example: Input::isKeyPressed(SDL_SCANCODE_W)
    bool isKeyPressed(SDL_Scancode key);

    // Returns true only on the exact frame the key transitioned from up to down.
    // Useful for toggles (like the scaling mode switch in Task 6) so holding
    // the key doesn't rapidly re-trigger the toggle every frame.
    bool isKeyJustPressed(SDL_Scancode key);

}
