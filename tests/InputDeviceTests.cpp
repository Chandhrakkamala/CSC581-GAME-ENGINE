#include "engine/Engine.hpp"
#include "engine/Input.hpp"
#include <array>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* why) {
    if (!ok) {
        throw std::runtime_error(why);
    }
}

SDL_Event keyEvent(SDL_EventType type, SDL_Scancode code, bool repeat = false) {
    SDL_Event e{};
    e.type = type;
    e.key.type = type;
    e.key.scancode = code;
    e.key.repeat = repeat;
    return e;
}

void deviceEdges() {
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    engine::Input::reset();
    engine::Input::processEvent(keyEvent(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_SPACE));
    engine::Input::processEvent(keyEvent(SDL_EVENT_KEY_UP, SDL_SCANCODE_SPACE));
    engine::Input::update(keys.data(), keys.size());
    require(engine::Input::isKeyJustPressed(SDL_SCANCODE_SPACE),
            "a short press survives an all-released snapshot");
    require(engine::Input::isKeyJustReleased(SDL_SCANCODE_SPACE),
            "the same frame records the release");
    require(!engine::Input::isKeyPressed(SDL_SCANCODE_SPACE), "released key is not left held");
    engine::Input::update(keys.data(), keys.size());
    require(!engine::Input::isKeyJustPressed(SDL_SCANCODE_SPACE),
            "one physical press produces one edge frame");
    keys[SDL_SCANCODE_D] = true;
    engine::Input::update(keys.data(), keys.size());
    require(engine::Input::isKeyJustPressed(SDL_SCANCODE_D),
            "snapshot-only backend still detects press");
    engine::Input::processEvent(keyEvent(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_D, true));
    engine::Input::update(keys.data(), keys.size());
    require(!engine::Input::isKeyJustPressed(SDL_SCANCODE_D),
            "keyboard repeat is not another jump/action edge");
    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    engine::Input::processEvent(lost);
    engine::Input::update(keys.data(), keys.size());
    require(!engine::Input::isKeyPressed(SDL_SCANCODE_D), "losing focus releases held movement");
}

void realLoopConsumesDeviceEvents() {
    engine::Engine app("Input loop test", 320, 240);
    require(app.initialize(), "SDL test window initializes");
    auto down = keyEvent(SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F5);
    auto up = keyEvent(SDL_EVENT_KEY_UP, SDL_SCANCODE_F5);
    require(SDL_PushEvent(&down) && SDL_PushEvent(&up), "device pulse enters SDL event queue");
    bool observed = false;
    require(app.run(
                [&](float) {
                    observed = engine::Input::isKeyJustPressed(SDL_SCANCODE_F5);
                    app.stop();
                },
                [](SDL_Renderer*, int, int) {}),
            "one-update loop exits cleanly");
    require(observed, "Engine::run exposes a complete between-frame pulse to game controls");
}
} // namespace

int main() {
    try {
        deviceEdges();
        realLoopConsumesDeviceEvents();
        std::cout << "Short taps, repeat, focus loss, and SDL loop input passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
