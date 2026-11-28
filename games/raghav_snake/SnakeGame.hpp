#pragma once
// Snake client: phases (ready, playing, game over), keys -> InputEvents via the
// engine's pattern system, smooth drawing between grid cells, and pooled
// particle effects. All game rules live in SnakeBoard.
#include "SnakeBoard.hpp"

#include "engine/Engine.hpp"
#include "engine/event/CoreEvents.hpp"
#include "engine/input/InputPatterns.hpp"
#include "engine/memory/ObjectAllocator.hpp"
#include "engine/memory/StackAllocator.hpp"

#include <SDL3/SDL.h>

#include <vector>

namespace snake {

// Presentation only: a burst piece for eating, dashing and crashing.
struct Particle {
    float x = 0, y = 0, vx = 0, vy = 0, life = 0, maxLife = 0, size = 0;
    SDL_FColor color{1, 1, 1, 1};
};

class SnakeGame {
public:
    // autopilot: the game steers itself (demos and screenshot captures).
    SnakeGame(engine::Engine& app, bool autopilot = false);

    void update(float dt);
    void render(SDL_Renderer* renderer, int width, int height) const;
    SnakeBoard& board() { return board_; }

private:
    enum class Phase { Ready, Playing, Over };

    void startRound();
    void steerAutomatically();
    int reachableFrom(int x, int y);
    void burst(float cellX, float cellY, SDL_FColor color, int count, float speed);
    void updateParticles(float dt);

    engine::Engine& app_;
    SnakeBoard board_;
    engine::input::InputPatternSystem patterns_;
    engine::event::InputEventSystem inputs_{1};
    engine::memory::ObjectAllocator<Particle> particles_;
    std::vector<Particle*> liveParticles_;   // capacity reserved once
    engine::memory::StackAllocator aiScratch_;  // autopilot flood fills

    Phase phase_ = Phase::Ready;
    bool autopilot_ = false;
    bool showMemory_ = true;
    int best_ = 0;
    int lastScore_ = 0;
    int lastDashes_ = 0;
    int lastFoodX_ = 0, lastFoodY_ = 0;
    float clock_ = 0;      // seconds, for pulsing animations
    float shake_ = 0;      // seconds of screen shake left after a crash
    float overFor_ = 0;    // seconds since the game ended (autopilot restarts)
    mutable std::vector<SDL_FPoint> bodyPoints_;  // per-frame drawing buffer, reserved once
};

} // namespace snake
