#pragma once

#include "engine/net/Protocol.hpp"

namespace raghav_game {

constexpr uint32_t kPatrolNetworkId = 2001;

inline engine::net::PlatformPath movingPlatformPath() {
    return {1001, 650.0f, 700.0f, 950.0f, 700.0f,
            120.0f, 30.0f, 4'000'000, 0xE5BC64FF};
}

inline engine::net::PlatformPath patrolPath() {
    return {kPatrolNetworkId, 820.0f, 756.0f, 1048.0f, 756.0f,
            52.0f, 64.0f, 3'400'000, 0xFF9A2EFF};
}

} // namespace raghav_game
