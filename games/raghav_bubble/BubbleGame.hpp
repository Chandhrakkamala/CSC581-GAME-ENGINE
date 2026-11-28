#pragma once
// Bubble Burst client: turns keys into InputEvents and draws a Board.
// All game rules live in BubbleBoard; this class owns only presentation.
#include "BubbleBoard.hpp"

#include "engine/Engine.hpp"
#include "engine/event/CoreEvents.hpp"
#include "engine/input/InputPatterns.hpp"

#include <SDL3/SDL.h>

#include <random>

namespace bubble {

class BubbleGame {
public:
    // autopilot: the game aims and fires by itself (demos and screenshots).
    BubbleGame(engine::Engine& app, bool autopilot = false);

    void update(float dt);
    void render(SDL_Renderer* renderer, int width, int height) const;

    Board& board() { return board_; }

private:
    void autopilot(float dt);

    engine::Engine& app_;
    Board board_;
    engine::input::InputPatternSystem patterns_;
    engine::event::InputEventSystem inputs_{1};
    bool autopilot_ = false;
    bool showMemory_ = true;
    float autoTimer_ = 0;
    std::mt19937 autoRng_{4810};
};

} // namespace bubble
