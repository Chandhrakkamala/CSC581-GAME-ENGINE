#pragma once
#include <SDL3/SDL.h>
namespace engine::Input {
void update();
void reset();
bool isKeyPressed(SDL_Scancode key);
bool isKeyJustPressed(SDL_Scancode key);
bool isKeyJustReleased(SDL_Scancode key);
}
