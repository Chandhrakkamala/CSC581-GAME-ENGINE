#pragma once
#include <SDL3/SDL.h>
namespace engine::Scaling {
enum class Mode { Pixel, Proportional };
void setMode(Mode mode);
Mode mode();
void toggleMode();
SDL_FRect toScreenRect(const SDL_FRect& rect, int windowWidth, int windowHeight);
}
