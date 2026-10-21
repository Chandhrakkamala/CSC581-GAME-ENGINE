#include "engine/Input.hpp"
#include <cstdint>
#include <vector>

namespace {
std::vector<std::uint8_t> currentState;
std::vector<std::uint8_t> previousState;

bool stateAt(const std::vector<std::uint8_t>& state, SDL_Scancode key) {
    const auto index = static_cast<std::size_t>(key);
    return index < state.size() && state[index] != 0;
}
}

namespace engine::Input {
void update() {
    int count = 0;
    const bool* keyboard = SDL_GetKeyboardState(&count);
    update(keyboard, count);
}

void update(const bool* keyboard, int count) {
    previousState = currentState;
    if (!keyboard || count <= 0) {
        currentState.clear();
        previousState.clear();
        return;
    }

    currentState.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        currentState[static_cast<std::size_t>(i)] = keyboard[i] ? 1u : 0u;
    }

    if (previousState.size() != currentState.size()) {
        previousState.assign(currentState.size(), 0u);
    }
}

void reset() {
    currentState.clear();
    previousState.clear();
}

bool isKeyPressed(SDL_Scancode key) { return stateAt(currentState, key); }

bool isKeyJustPressed(SDL_Scancode key) {
    return stateAt(currentState, key) && !stateAt(previousState, key);
}

bool isKeyJustReleased(SDL_Scancode key) {
    return !stateAt(currentState, key) && stateAt(previousState, key);
}
}
