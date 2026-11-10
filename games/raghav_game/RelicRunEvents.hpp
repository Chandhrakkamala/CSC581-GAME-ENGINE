#pragma once
#include "engine/object/Scene.hpp"
#include <cstdint>

namespace raghav_game {
using engine::object::ObjectId;

// horizontal is held state; jump/restart are rising edges from device sampling.
struct Controls {
    float horizontal = 0;
    bool jump = false, restart = false;
};

struct RunInput {
    Controls controls;
};
enum class ContactKind { Landing, DeathZone, Hazard, Fall, Collectible, Exit, Switch };

struct RunCollision {
    ObjectId target = 0;
    ContactKind kind = ContactKind::Landing;
    std::uint64_t generation = 0;
    float top = 0;
};

struct RunDeath {
    ObjectId destination = 0;
    std::uint64_t generation = 0;
};

struct RunSpawn {
    ObjectId destination = 0;
    std::uint64_t generation = 0;
};

struct SwitchTouched {};

struct SwitchRequest {
    std::uint32_t actor = 0, target = 0;
};

struct GateOpened {
    std::uint64_t revision = 0;
};
} // namespace raghav_game
