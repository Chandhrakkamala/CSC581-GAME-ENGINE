#pragma once

#include "engine/Engine.hpp"
#include "engine/Entity.hpp"

#include <vector>

namespace raghav_game {

class CyberpunkEscape {
public:
    explicit CyberpunkEscape(engine::Engine& app);

    void update(float deltaSeconds);
    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;

private:
    void resetLevel();
    // Returns true when falling reset the level, so the caller can stop this frame.
    bool updatePlayer(float deltaSeconds);
    void updateDrone(float deltaSeconds);
    void resolvePlatformLandings(const SDL_FRect& previousPlayerBounds);
    void renderCompletionOverlay(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;
    void renderScaleModeIndicator(SDL_Renderer* renderer, int windowWidth, int windowHeight) const;

    engine::Engine& app_;
    engine::Entity player_;
    engine::Entity drone_;
    engine::Entity exitTerminal_;
    std::vector<engine::Entity> platforms_;

    float dronePatrolLeft_ = 760.0f;
    float dronePatrolRight_ = 920.0f;
    float droneDirection_ = 1.0f;
    bool grounded_ = false;
    bool completed_ = false;
};

} // namespace raghav_game
