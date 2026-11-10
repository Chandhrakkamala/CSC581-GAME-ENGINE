#pragma once
#include <SDL3/SDL.h>

namespace engine::Input {
void update();
// Preserve device edges even when a press and release both arrive between
// keyboard snapshots. This collects SDL device data, not gameplay events.
void processEvent(const SDL_Event& event);
// Alternate keyboard backend, also useful for deterministic input tests.
void update(const bool* keyboard, int count);
void reset();
bool isKeyPressed(SDL_Scancode key);
bool isKeyJustPressed(SDL_Scancode key);
bool isKeyJustReleased(SDL_Scancode key);
} // namespace engine::Input
