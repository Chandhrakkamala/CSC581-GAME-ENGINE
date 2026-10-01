#pragma once
// Level shared by the demo server and client. Static platforms are built
// locally by every client (they never change, so they are never sent); moving
// platforms are defined once here and computed from time by whoever owns them.
#include "engine/Entity.hpp"
#include "engine/net/Protocol.hpp"

#include <vector>

namespace demo {

constexpr float kWorldWidth = 1280.0f;
constexpr float kWorldHeight = 720.0f;

std::vector<engine::Entity> staticPlatforms();
std::vector<engine::net::PlatformPath> movingPlatforms();
SDL_Color playerColor(uint32_t id);

} // namespace demo
