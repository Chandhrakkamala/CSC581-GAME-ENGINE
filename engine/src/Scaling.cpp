#include "engine/Scaling.hpp"

namespace {
engine::Scaling::Mode activeMode = engine::Scaling::Mode::Pixel;
SDL_FPoint logicalReferenceSize{1920.0f, 1080.0f};
}

namespace engine::Scaling {
void setMode(Mode mode) { activeMode = mode; }
Mode mode() { return activeMode; }
void toggleMode() { activeMode = activeMode == Mode::Pixel ? Mode::Proportional : Mode::Pixel; }

bool setReferenceSize(float width, float height) {
    if (width <= 0.0f || height <= 0.0f) return false;
    logicalReferenceSize = {width, height};
    return true;
}

SDL_FPoint referenceSize() { return logicalReferenceSize; }

SDL_FPoint proportionalFactors(int windowWidth, int windowHeight) {
    if (windowWidth <= 0 || windowHeight <= 0) return {1.0f, 1.0f};
    return {
        static_cast<float>(windowWidth) / logicalReferenceSize.x,
        static_cast<float>(windowHeight) / logicalReferenceSize.y
    };
}

SDL_FPoint toScreenPoint(const SDL_FPoint& point, int windowWidth, int windowHeight) {
    if (activeMode == Mode::Pixel) return point;
    const SDL_FPoint scale = proportionalFactors(windowWidth, windowHeight);
    return {point.x * scale.x, point.y * scale.y};
}

SDL_FRect toScreenRect(const SDL_FRect& rect, int width, int height) {
    if (activeMode == Mode::Pixel) return rect;
    const SDL_FPoint scale = proportionalFactors(width, height);
    return {rect.x * scale.x, rect.y * scale.y, rect.w * scale.x, rect.h * scale.y};
}
}
