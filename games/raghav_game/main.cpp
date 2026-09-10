#include "RelicRun.hpp"
#include "engine/Engine.hpp"

int main(int, char**) {
    engine::Engine app("Relic Run");
    if (!app.initialize()) return 1;

    raghav_game::RelicRun game(app);
    return app.run(
        [&](float deltaSeconds) { game.update(deltaSeconds); },
        [&](SDL_Renderer* renderer, int width, int height) { game.render(renderer, width, height); })
        ? 0
        : 1;
}
