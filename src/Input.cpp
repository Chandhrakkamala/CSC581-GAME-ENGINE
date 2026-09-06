#include "Input.h"
#include <vector>

namespace {
    const bool *g_currentState = nullptr;
    std::vector<Uint8> g_previousState;
    int g_numKeys = 0;
}

namespace Input {

    void update() {
        g_currentState = SDL_GetKeyboardState(&g_numKeys);

        if ((int)g_previousState.size() != g_numKeys) {
            g_previousState.assign(g_numKeys, 0);
        }
    }

    bool isKeyPressed(SDL_Scancode key) {
        if (!g_currentState || key < 0 || key >= g_numKeys) {
            return false;
        }
        return g_currentState[key];
    }

    bool isKeyJustPressed(SDL_Scancode key) {
        if (!g_currentState || key < 0 || key >= g_numKeys) {
            return false;
        }
        bool now = g_currentState[key];
        bool before = g_previousState[key];

        // Store this frame's state for next frame's comparison.
        g_previousState[key] = now;

        return now && !before;
    }

}
