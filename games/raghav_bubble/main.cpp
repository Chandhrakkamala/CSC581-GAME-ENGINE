// Bubble Burst entry point.
//   bubble_burst                     play
//   bubble_burst --demo              the game plays itself
//   bubble_burst --frames N --capture shot.bmp   render N frames, save the last one
#include "BubbleGame.hpp"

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
        std::cerr << error.what() << "\nUsage: bubble_burst [--demo] [--frames N] [--capture FILE.bmp]\n";
        return 1;
    }

    engine::Engine app("Bubble Burst", 1280, 900);
    if (!app.initialize()) return 1;
    app.setMaxFrameRate(144);
    // Captures must look the same on every machine: fixed 60 Hz steps.
    if (capture.limit) app.setMaxDelta(1.0f / 60);

    bubble::BubbleGame game(app, demo);
    const bool ok = app.run(
        [&](float dt) {
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) app.togglePause();
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app.stop();
            game.update(capture.limit ? 1.0f / 60 : dt);
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            game.render(renderer, width, height);
            if (capture.rendered(renderer)) app.stop();
        });
    return ok && !capture.failed ? 0 : 1;
}
