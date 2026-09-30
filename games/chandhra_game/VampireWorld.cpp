#include "VampireWorld.hpp"

#include "engine/Collision.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace vampire {

// ---------------------------------------------------------------- level

SDL_FRect fieldRect() {
    return SDL_FRect{kFieldMargin, kFieldMargin, kWorldWidth - 2.0f * kFieldMargin,
                     kWorldHeight - 2.0f * kFieldMargin};
}

Graveyard makeGraveyard() {
    const SDL_Color stone{96, 100, 108, 255};
    const SDL_Color bark{58, 40, 26, 255};
    const SDL_Color rock{90, 90, 96, 255};
    const SDL_Color leaf{22, 84, 30, 255};
    Graveyard g;
    g.tombstones = {
        engine::Entity(520.0f, 320.0f, 64.0f, 78.0f, stone),
        engine::Entity(1340.0f, 320.0f, 64.0f, 78.0f, stone),
        engine::Entity(520.0f, 760.0f, 64.0f, 78.0f, stone),
        engine::Entity(1340.0f, 760.0f, 64.0f, 78.0f, stone),
    };
    g.trees = {
        engine::Entity(930.0f, 230.0f, 60.0f, 60.0f, bark),
        engine::Entity(930.0f, 800.0f, 60.0f, 60.0f, bark),
    };
    g.rocks = {
        engine::Entity(300.0f, 560.0f, 34.0f, 34.0f, rock),
        engine::Entity(1580.0f, 560.0f, 34.0f, 34.0f, rock),
        engine::Entity(760.0f, 900.0f, 26.0f, 26.0f, rock),
        engine::Entity(1120.0f, 190.0f, 26.0f, 26.0f, rock),
    };
    g.bushes = {
        engine::Entity(220.0f, 220.0f, 46.0f, 46.0f, leaf),
        engine::Entity(1660.0f, 240.0f, 46.0f, 46.0f, leaf),
        engine::Entity(220.0f, 900.0f, 46.0f, 46.0f, leaf),
        engine::Entity(1660.0f, 880.0f, 46.0f, 46.0f, leaf),
    };
    return g;
}

SDL_Color playerColor(uint32_t playerId) {
    static const std::array<SDL_Color, 6> palette{{
        {158, 40, 52, 255},   // crimson (the original single-player color)
        {40, 110, 170, 255},  // blue
        {200, 150, 40, 255},  // gold
        {60, 150, 90, 255},   // green
        {150, 70, 170, 255},  // violet
        {210, 110, 60, 255},  // orange
    }};
    return palette[(playerId == 0 ? 0 : playerId - 1) % palette.size()];
}

SDL_FPoint spawnPoint(uint32_t playerId) {
    // Around the center of the field, spread out so players do not overlap.
    static const std::array<SDL_FPoint, 6> offsets{{
        {0.0f, 0.0f}, {-150.0f, 0.0f}, {150.0f, 0.0f},
        {0.0f, -140.0f}, {0.0f, 140.0f}, {-150.0f, -140.0f},
    }};
    const SDL_FPoint o = offsets[(playerId == 0 ? 0 : playerId - 1) % offsets.size()];
    return SDL_FPoint{kWorldWidth * 0.5f - kSurvivorSize * 0.5f + o.x,
                      kWorldHeight * 0.5f - kSurvivorSize * 0.5f + o.y};
}

// ---------------------------------------------------------------- player status

std::string encodeStatus(const PlayerStatus& s) {
    char buffer[160];
    std::snprintf(buffer, sizeof buffer, "fx=%.3f fy=%.3f hop=%.1f alive=%d paused=%d time=%.3f speed=%.2f",
                  s.facingX, s.facingY, s.hop, s.alive ? 1 : 0, s.paused ? 1 : 0, s.survivalSeconds, s.speed);
    // snprintf follows the C locale; the engine never changes it, so '.' is
    // the decimal separator on every machine.
    return buffer;
}

PlayerStatus decodeStatus(const std::string& extra) {
    PlayerStatus s;
    std::istringstream stream(extra);
    std::string token;
    while (stream >> token) {
        const auto eq = token.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = token.substr(0, eq);
        const char* value = token.c_str() + eq + 1;
        if (key == "fx") s.facingX = std::strtof(value, nullptr);
        else if (key == "fy") s.facingY = std::strtof(value, nullptr);
        else if (key == "hop") s.hop = std::strtof(value, nullptr);
        else if (key == "alive") s.alive = std::atoi(value) != 0;
        else if (key == "paused") s.paused = std::atoi(value) != 0;
        else if (key == "time") s.survivalSeconds = std::strtod(value, nullptr);
        else if (key == "speed") s.speed = std::strtod(value, nullptr);
    }
    return s;
}

bool isBat(const engine::net::EntityState& state) {
    return state.kind == engine::net::EntityKind::Object && state.id >= kBatIdBase &&
           state.id < kBatIdBase + 100;
}

// ---------------------------------------------------------------- bats

BatSwarm::BatSwarm() { reset(); }

void BatSwarm::reset() {
    auto makeBat = [](uint32_t id, float x, float y, float w, float h, SDL_Color skin, const char* seed) {
        Bat bat;
        bat.state.id = id;
        bat.state.kind = engine::net::EntityKind::Object;
        bat.state.x = x;
        bat.state.y = y;
        bat.state.width = w;
        bat.state.height = h;
        bat.state.rgba = engine::net::packColor(skin);
        bat.state.extra = seed;  // wing-flap phase offset, so the bats flap out of step
        bat.spawnX = x;
        bat.spawnY = y;
        return bat;
    };
    bats_ = {
        makeBat(kBatIdBase + 1, 1650.0f, 220.0f, 84.0f, 60.0f, SDL_Color{72, 22, 84, 255}, "seed=0"),
        makeBat(kBatIdBase + 2, 230.0f, 900.0f, 78.0f, 56.0f, SDL_Color{58, 16, 68, 255}, "seed=1.7"),
    };
}

void BatSwarm::update(float dt, const std::vector<engine::net::EntityState>& players) {
    for (Bat& bat : bats_) {
        const float batCx = bat.state.x + bat.state.width * 0.5f;
        const float batCy = bat.state.y + bat.state.height * 0.5f;

        // Nearest player who is alive and not paused.
        bat.target.reset();
        float bestDistance = std::numeric_limits<float>::max();
        float goalX = 0.0f, goalY = 0.0f;
        for (const engine::net::EntityState& player : players) {
            const PlayerStatus status = decodeStatus(player.extra);
            if (!status.alive || status.paused) continue;
            const float px = player.x + player.width * 0.5f;
            const float py = player.y + player.height * 0.5f;
            const float distance = std::hypot(px - batCx, py - batCy);
            if (distance < bestDistance) {
                bestDistance = distance;
                bat.target = player.id;
                goalX = px;
                goalY = py;
            }
        }

        // Nobody to chase: fly home.
        if (!bat.target) {
            goalX = bat.spawnX + bat.state.width * 0.5f;
            goalY = bat.spawnY + bat.state.height * 0.5f;
        }

        const float dx = goalX - batCx;
        const float dy = goalY - batCy;
        const float distance = std::hypot(dx, dy);
        const bool arrivedHome = !bat.target && distance < 4.0f;
        if (distance > 0.0001f && !arrivedHome) {
            bat.state.velocityX = dx / distance * kBatSpeed;
            bat.state.velocityY = dy / distance * kBatSpeed;
        } else {
            bat.state.velocityX = 0.0f;
            bat.state.velocityY = 0.0f;
        }
        bat.state.x += bat.state.velocityX * dt;
        bat.state.y += bat.state.velocityY * dt;
    }
}

std::vector<engine::net::EntityState> BatSwarm::states() const {
    std::vector<engine::net::EntityState> result;
    result.reserve(bats_.size());
    for (const Bat& bat : bats_) result.push_back(bat.state);
    return result;
}

std::optional<uint32_t> BatSwarm::targetOf(std::size_t index) const {
    return index < bats_.size() ? bats_[index].target : std::nullopt;
}

bool touches(const engine::Entity& survivor, const engine::net::EntityState& bat) {
    return engine::Collision::overlaps(survivor, engine::net::toEntity(bat));
}

void resolveBlocking(engine::Entity& mover, const engine::Entity& solid) {
    const engine::Collision::Manifold m = engine::Collision::manifold(mover, solid);
    if (!m.colliding) return;
    mover.x += m.normal.x * m.depth;
    mover.y += m.normal.y * m.depth;
    if (m.normal.x != 0.0f) mover.velocityX = 0.0f;
    if (m.normal.y != 0.0f) mover.velocityY = 0.0f;
}

} // namespace vampire
