#pragma once

#include "RelicRunState.hpp"
#include "engine/Engine.hpp"
#include "engine/Entity.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace raghav_game {

class RelicRun {
public:
    struct MovingPlatform {
        uint32_t id;
        engine::Entity entity;
        float dx = 0.0f;
        float dy = 0.0f;
    };

    explicit RelicRun(engine::Engine& app);

    void update(float deltaSeconds);
    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;
    void setPlayerId(uint32_t id);
    void setRemoteWorld(std::vector<engine::Entity> players,
                        std::vector<MovingPlatform> platforms,
                        std::optional<engine::Entity> patrol);
    const engine::Entity& player() const noexcept { return player_; }

private:
    void resetLevel();
    bool updatePlayer(float deltaSeconds);
    void updatePatrol(float deltaSeconds);
    void resolvePlatformLandings(const SDL_FRect& previousPlayerBounds);
    void renderHud(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;
    void renderCompletionOverlay(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;

    engine::Engine& app_;
    engine::Entity player_;
    engine::Entity patrolEnemy_;
    engine::Entity relic_;
    engine::Entity exitDoor_;
    std::vector<engine::Entity> platforms_;
    std::vector<engine::Entity> fireHazards_;
    std::vector<engine::Entity> jewels_;
    std::vector<engine::Entity> remotePlayers_;
    std::vector<MovingPlatform> movingPlatforms_;
    std::optional<engine::Entity> remotePatrol_;
    RelicRunState state_;

    float patrolDirection_ = 1.0f;
    bool grounded_ = false;
    bool networked_ = false;
    uint32_t playerId_ = 0;
    uint32_t standingOn_ = 0;
};

} // namespace raghav_game
