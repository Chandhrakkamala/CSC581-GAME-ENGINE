#include "engine/Scaling.hpp"
namespace { engine::Scaling::Mode activeMode = engine::Scaling::Mode::Pixel; }
namespace engine::Scaling {
void setMode(Mode mode) { activeMode = mode; }
Mode mode() { return activeMode; }
void toggleMode() { activeMode = activeMode == Mode::Pixel ? Mode::Proportional : Mode::Pixel; }
SDL_FRect toScreenRect(const SDL_FRect& rect, int width, int height) {
    if (activeMode == Mode::Pixel) return rect;
    const float sx = static_cast<float>(width) / 1920.0f;
    const float sy = static_cast<float>(height) / 1080.0f;
    return {rect.x * sx, rect.y * sy, rect.w * sx, rect.h * sy};
}
}
