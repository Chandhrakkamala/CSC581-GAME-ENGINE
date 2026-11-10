#include "RelicRun.hpp"
#include "CaptureRun.hpp"
#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"

int main(int argc, char** argv) {
    raghav_game::CaptureRun capture;
    bool inspectRight = false;
    bool inspectHidden = false;
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--frames" && i + 1 < argc) {
                capture.setLimit(argv[++i]);
            } else if (arg == "--capture" && i + 1 < argc) {
                capture.path = argv[++i];
            } else if (arg == "--inspect-right") {
                inspectRight = true;
            } else if (arg == "--inspect-hidden") {
                inspectHidden = true;
            } else {
                throw std::invalid_argument("Unknown option");
            }
        }
        if (!capture.path.empty() && !capture.limit) {
            throw std::invalid_argument("Capture requires --frames");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what()
                  << "\nUsage: raghav_game [--frames N] [--capture FILE.bmp] [--inspect-right] "
                     "[--inspect-hidden]\n";
        return 1;
    }
    engine::Engine app("Relic Run", 1280, 720);
    if (!app.initialize()) {
        return 1;
    }
    engine::Scaling::setReferenceSize(1920, 1080);
    engine::Scaling::setMode(engine::Scaling::Mode::Proportional);
    app.setMaxFrameRate(144);

    raghav_game::RelicRun game(app);
    game.showHiddenObjects(inspectHidden);
    if (inspectRight) {
        auto& player =
            game.world().scene().get<engine::object::Transform>(raghav_game::kLocalPlayer);
        player.x = 2800;
        player.y = 496;
    }
    const bool ok = app.run(
        [&](float deltaSeconds) {
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) {
                app.togglePause();
            }
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_1)) {
                app.setTimeScale(0.5);
            }
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_2)) {
                app.setTimeScale(1.0);
            }
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_3)) {
                app.setTimeScale(2.0);
            }
            game.update(deltaSeconds);
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
                app.stop();
            }
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            game.render(renderer, width, height);
            if (capture.rendered(renderer)) {
                app.stop();
            }
        });
    return ok && !capture.failed ? 0 : 1;
}
