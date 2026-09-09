#include "engine/Input.hpp"
#include <vector>
namespace { std::vector<bool> currentState, previousState; }
namespace engine::Input {
void update() {
    previousState = currentState;
    int count = 0;
    const bool* keyboard = SDL_GetKeyboardState(&count);
    currentState.assign(count, false);
    for (int i = 0; i < count; ++i) currentState[i] = keyboard[i];
    if (previousState.size() != currentState.size()) previousState.assign(currentState.size(), false);
}
bool isKeyPressed(SDL_Scancode key) {
    const auto i = static_cast<std::size_t>(key);
    return i < currentState.size() && currentState[i];
}
bool isKeyJustPressed(SDL_Scancode key) {
    const auto i = static_cast<std::size_t>(key);
    return i < currentState.size() && currentState[i] && !previousState[i];
}
}
