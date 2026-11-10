#include "engine/Input.hpp"
#include <cstdint>
#include <vector>

namespace {
std::vector<std::uint8_t> currentState;
std::vector<std::uint8_t> previousState;
std::vector<std::uint8_t> pendingPress(SDL_SCANCODE_COUNT), pendingRelease(SDL_SCANCODE_COUNT);
std::vector<std::uint8_t> pressed(SDL_SCANCODE_COUNT), released(SDL_SCANCODE_COUNT);
bool lostFocus = false;

bool stateAt(const std::vector<std::uint8_t>& state, SDL_Scancode key) {
    const auto index = static_cast<std::size_t>(key);
    return index < state.size() && state[index] != 0;
}
} // namespace

namespace engine::Input {
void processEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        lostFocus = true;
        return;
    }
    if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) {
        return;
    }
    const auto key = static_cast<std::size_t>(event.key.scancode);
    if (key >= SDL_SCANCODE_COUNT) {
        return;
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        pendingPress[key] = 1;
    }
    if (event.type == SDL_EVENT_KEY_UP) {
        pendingRelease[key] = 1;
    }
}

void update() {
    int count = 0;
    const bool* keyboard = SDL_GetKeyboardState(&count);
    update(keyboard, count);
}

void update(const bool* keyboard, int count) {
    previousState = currentState;
    pressed.swap(pendingPress);
    released.swap(pendingRelease);
    pendingPress.assign(SDL_SCANCODE_COUNT, 0);
    pendingRelease.assign(SDL_SCANCODE_COUNT, 0);
    if (!keyboard || count <= 0) {
        currentState.clear();
        previousState.clear();
        pressed.assign(SDL_SCANCODE_COUNT, 0);
        released.assign(SDL_SCANCODE_COUNT, 0);
        lostFocus = false;
        return;
    }

    currentState.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        currentState[static_cast<std::size_t>(i)] = !lostFocus && keyboard[i] ? 1u : 0u;
    }

    if (previousState.size() != currentState.size()) {
        previousState.assign(currentState.size(), 0u);
    }
    if (lostFocus) {
        pressed.assign(SDL_SCANCODE_COUNT, 0);
    }
    lostFocus = false;
}

void reset() {
    currentState.clear();
    previousState.clear();
    pendingPress.assign(SDL_SCANCODE_COUNT, 0);
    pendingRelease.assign(SDL_SCANCODE_COUNT, 0);
    pressed.assign(SDL_SCANCODE_COUNT, 0);
    released.assign(SDL_SCANCODE_COUNT, 0);
    lostFocus = false;
}

bool isKeyPressed(SDL_Scancode key) {
    return stateAt(currentState, key);
}

bool isKeyJustPressed(SDL_Scancode key) {
    return stateAt(pressed, key) || (stateAt(currentState, key) && !stateAt(previousState, key));
}

bool isKeyJustReleased(SDL_Scancode key) {
    return stateAt(released, key) || (!stateAt(currentState, key) && stateAt(previousState, key));
}
} // namespace engine::Input
