#pragma once

#include "RelicRunState.hpp"
#include "engine/Engine.hpp"
#include "engine/Entity.hpp"

#include <vector>

namespace raghav_game {

class RelicRun {
public:
    explicit RelicRun(engine::Engine& app);

    void update(float deltaSeconds);
    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;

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
    RelicRunState state_;

    float patrolDirection_ = 1.0f;
    bool grounded_ = false;
};

} // namespace raghav_game
