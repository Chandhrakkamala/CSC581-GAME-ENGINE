#pragma once
#include <SDL3/SDL.h>
namespace engine::Input {
void update();
// Alternate keyboard backend, also useful for deterministic input tests.
void update(const bool* keyboard, int count);
void reset();
bool isKeyPressed(SDL_Scancode key);
bool isKeyJustPressed(SDL_Scancode key);
bool isKeyJustReleased(SDL_Scancode key);
}
