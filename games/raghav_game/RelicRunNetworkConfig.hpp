#pragma once

#include "engine/net/Protocol.hpp"
#include "RelicRunWorld.hpp"

namespace raghav_game {

constexpr uint32_t kPatrolNetworkId = kPatrolId;

inline engine::net::PlatformPath movingPlatformPath() {
    return {kShuttleId, 1960,840,2320,840,160,30,6'000'000,0xE5BC64FF};
}

inline engine::net::PlatformPath liftPath() {
    return {kLiftId,2600,840,2600,560,160,30,8'000'000,0xA0D26EFF};
}

inline engine::net::PlatformPath patrolPath() {
    return {kPatrolNetworkId, 820.0f, 756.0f, 1048.0f, 756.0f,
            52.0f, 64.0f, 3'400'000, 0xFF9A2EFF};
}

} // namespace raghav_game
