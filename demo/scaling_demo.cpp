#include "engine/Engine.hpp"
#include "engine/Entity.hpp"
#include "engine/Input.hpp"
#include "engine/Scaling.hpp"

int main() {
    engine::Engine app("Engine scaling: O toggles, Escape closes", 960, 540);
    if (!app.initialize()) return 1;
    engine::Entity rectangle(240, 160, 180, 100, {74,225,255,255});
    return app.run([&](float) {
        if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) app.stop();
    }, [&](SDL_Renderer* r, int w, int h) {
        rectangle.render(r,w,h);
        SDL_SetRenderDrawColor(r,255,255,255,255);
        SDL_RenderDebugText(r,20,20,engine::Scaling::mode()==engine::Scaling::Mode::Pixel ? "PIXEL - O TO TOGGLE" : "PROPORTIONAL - O TO TOGGLE");
    }) ? 0 : 1;
}
