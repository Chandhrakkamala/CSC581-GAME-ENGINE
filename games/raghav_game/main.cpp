#include "engine/Engine.hpp"
#include "engine/Entity.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
int main(int, char**) {
    engine::Engine app("Raghav Game Scaffold");
    if (!app.initialize()) return 1;
    engine::Entity player(180, 860, 48, 64, {250,210,70,255});
    engine::Entity ground(0, 1000, 1920, 80, {65,105,70,255});
    app.run([&](float dt) {
        player.velocityX = 0;
        if (engine::Input::isKeyPressed(SDL_SCANCODE_A)) player.velocityX = -260;
        if (engine::Input::isKeyPressed(SDL_SCANCODE_D)) player.velocityX = 260;
        if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) engine::Scaling::toggleMode();
        player.update(dt);
    }, [&](SDL_Renderer* renderer, int width, int height) {
        ground.render(renderer, width, height); player.render(renderer, width, height);
    });
}
