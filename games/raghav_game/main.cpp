#include "RelicRun.hpp"
#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"

int main(int, char**) {
    engine::Engine app("Relic Run");
    if (!app.initialize()) return 1;

    raghav_game::RelicRun game(app);
    return app.run(
        [&](float deltaSeconds) {
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) app.togglePause();
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_1)) app.setTimeScale(0.5);
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_2)) app.setTimeScale(1.0);
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_3)) app.setTimeScale(2.0);
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_O)) engine::Scaling::toggleMode();
            if (!app.isPaused()) game.update(deltaSeconds);
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app.stop();
        },
        [&](SDL_Renderer* renderer, int width, int height) { game.render(renderer, width, height); })
        ? 0
        : 1;
}
