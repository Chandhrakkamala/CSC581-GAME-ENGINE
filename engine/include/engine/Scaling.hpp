#pragma once
#include <SDL3/SDL.h>
namespace engine::Scaling {
enum class Mode { Pixel, Proportional };

void setMode(Mode mode);
Mode mode();
void toggleMode();

bool setReferenceSize(float width, float height);
SDL_FPoint referenceSize();
SDL_FPoint proportionalFactors(int windowWidth, int windowHeight);
SDL_FPoint toScreenPoint(const SDL_FPoint& point, int windowWidth, int windowHeight);
SDL_FRect toScreenRect(const SDL_FRect& rect, int windowWidth, int windowHeight);
}
