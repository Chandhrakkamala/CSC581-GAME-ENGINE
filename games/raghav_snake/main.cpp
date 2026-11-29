// Snake entry point.
//   snake                                  play
//   snake --demo                           the game steers itself
//   snake --frames N --capture shot.bmp    render N frames, save the last one
#include "SnakeGame.hpp"

#include "../raghav_game/CaptureRun.hpp"
#include "engine/Engine.hpp"
#include "engine/Input.hpp"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    raghav_game::CaptureRun capture;
    bool demo = false;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--frames" && i + 1 < argc) capture.setLimit(argv[++i]);
            else if (arg == "--capture" && i + 1 < argc) capture.path = argv[++i];
            else if (arg == "--demo") demo = true;
            else throw std::invalid_argument("Unknown option " + arg);
        }
        if (!capture.path.empty() && !capture.limit) throw std::invalid_argument("Capture requires --frames");
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\nUsage: snake [--demo] [--frames N] [--capture FILE.bmp]\n";
        return 1;
    }

    // Fits a 1080p screen with the title bar and taskbar; the canvas scales
    // to whatever size the player resizes the window to.
    engine::Engine app("Snake", 1000, 860);
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);

    snake::SnakeGame game(app, demo);
    const bool ok = app.run(
        [&](float dt) {
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app.stop();
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) app.togglePause();
            // Captures use fixed 60 Hz steps so the same command gives the same picture.
            game.update(capture.limit ? 1.0f / 60 : dt);
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            game.render(renderer, width, height);
            if (capture.rendered(renderer)) app.stop();
        });
    return ok && !capture.failed ? 0 : 1;
}
