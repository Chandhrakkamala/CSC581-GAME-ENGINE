#include "engine/net/Protocol.hpp"

namespace engine::net {

const char* modeName(ServerMode mode) {
    switch (mode) {
    case ServerMode::ClientServer: return "cs";
    case ServerMode::PeerToPeer: return "p2p";
    case ServerMode::LobbyOnly: return "lobby";
    }
    return "cs";
}

bool parseMode(const std::string& name, ServerMode& mode) {
    if (name == "cs") mode = ServerMode::ClientServer;
    else if (name == "p2p") mode = ServerMode::PeerToPeer;
    else if (name == "lobby") mode = ServerMode::LobbyOnly;
    else return false;
    return true;
}

EntityState PlatformPath::stateAt(int64_t timeUs) const {
    const int64_t period = periodUs > 1 ? periodUs : 2;
    const int64_t half = period / 2;
    const int64_t phase = ((timeUs % period) + period) % period;  // also correct for negative time
    const bool outbound = phase < half;
    const int64_t travelled = outbound ? phase : period - phase;
    const double fraction = static_cast<double>(travelled) / static_cast<double>(half);
    const double halfSeconds = static_cast<double>(half) / 1'000'000.0;
    const double direction = outbound ? 1.0 : -1.0;

    EntityState state;
    state.id = id;
    state.kind = EntityKind::Platform;
    state.x = static_cast<float>(startX + (endX - startX) * fraction);
    state.y = static_cast<float>(startY + (endY - startY) * fraction);
    state.width = width;
    state.height = height;
    state.velocityX = static_cast<float>(direction * (endX - startX) / halfSeconds);
    state.velocityY = static_cast<float>(direction * (endY - startY) / halfSeconds);
    state.rgba = rgba;
    return state;
}

std::vector<EntityState> platformStatesAt(const std::vector<PlatformPath>& paths, int64_t timeUs) {
    std::vector<EntityState> states;
    states.reserve(paths.size());
    for (const PlatformPath& path : paths) states.push_back(path.stateAt(timeUs));
    return states;
}

std::string endpoint(const std::string& host, int port) {
    return "tcp://" + host + ":" + std::to_string(port);
}

} // namespace engine::net
