#include "engine/Engine.hpp"
#include "engine/Entity.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"
int main(int, char**) {
    engine::Engine app("Chandhra Game Scaffold");
    if (!app.initialize()) return 1;
    engine::Entity runner(180, 900, 56, 56, {220,90,180,255});
    engine::Entity ground(0, 1000, 1920, 80, {55,55,80,255});
    engine::Entity obstacle(1100, 930, 40, 70, {245,80,80,255});
    return app.run([&](float dt) {
        obstacle.velocityX = -180; obstacle.update(dt);
        if (obstacle.x + obstacle.width < 0) obstacle.x = 1920;
        if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) engine::Scaling::toggleMode();
    }, [&](SDL_Renderer* renderer, int width, int height) {
        ground.render(renderer, width, height); runner.render(renderer, width, height); obstacle.render(renderer, width, height);
    }) ? 0 : 1;
}
