#include "DemoWorld.hpp"

#include <array>

namespace demo {

std::vector<engine::Entity> staticPlatforms() {
    const SDL_Color stone{92, 98, 112, 255};
    return {
        engine::Entity(0.0f, 660.0f, kWorldWidth, 60.0f, stone),   // ground
        engine::Entity(60.0f, 470.0f, 200.0f, 24.0f, stone),       // left ledge
        engine::Entity(1020.0f, 470.0f, 200.0f, 24.0f, stone),     // right ledge
        engine::Entity(540.0f, 230.0f, 200.0f, 24.0f, stone),      // top ledge
    };
}

std::vector<engine::net::PlatformPath> movingPlatforms() {
    engine::net::PlatformPath horizontal;
    horizontal.id = 1001;
    horizontal.startX = 300.0f;  horizontal.startY = 560.0f;
    horizontal.endX = 820.0f;    horizontal.endY = 560.0f;
    horizontal.width = 160.0f;   horizontal.height = 22.0f;
    horizontal.periodUs = 6'000'000;
    horizontal.rgba = 0xD9A441FF;

    engine::net::PlatformPath vertical;
    vertical.id = 1002;
    vertical.startX = 860.0f;    vertical.startY = 560.0f;
    vertical.endX = 860.0f;      vertical.endY = 300.0f;
    vertical.width = 130.0f;     vertical.height = 22.0f;
    vertical.periodUs = 5'000'000;
    vertical.rgba = 0x4FB38AFF;

    engine::net::PlatformPath diagonal;
    diagonal.id = 1003;
    diagonal.startX = 270.0f;    diagonal.startY = 380.0f;
    diagonal.endX = 470.0f;      diagonal.endY = 260.0f;
    diagonal.width = 120.0f;     diagonal.height = 22.0f;
    diagonal.periodUs = 4'000'000;
    diagonal.rgba = 0xB36BD9FF;

    return {horizontal, vertical, diagonal};
}

SDL_Color playerColor(uint32_t id) {
    static const std::array<SDL_Color, 6> palette{{
        {74, 225, 255, 255}, {255, 120, 90, 255}, {140, 230, 100, 255},
        {255, 214, 60, 255}, {200, 130, 255, 255}, {255, 150, 200, 255},
    }};
    return palette[id % palette.size()];
}

} // namespace demo
