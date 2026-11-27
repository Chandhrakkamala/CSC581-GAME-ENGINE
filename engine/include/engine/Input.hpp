#pragma once
#include <SDL3/SDL.h>
#include <cstdint>
#include <vector>

namespace engine::Input {
void update();
// Preserve device edges even when a press and release both arrive between
// keyboard snapshots. This collects SDL device data, not gameplay events.
void processEvent(const SDL_Event& event);
// Alternate keyboard backend, also useful for deterministic input tests.
void update(const bool* keyboard, int count);
void reset();
bool isKeyPressed(SDL_Scancode key);
bool isKeyJustPressed(SDL_Scancode key);
bool isKeyJustReleased(SDL_Scancode key);

// Milestone 5: the key edges of the last update(), in the order they happened.
// Edges seen as SDL events keep SDL's timestamp (nanoseconds, same base as
// SDL_GetTicksNS); edges found only by comparing snapshots (snapshot backend,
// focus loss) come after them with timestampNs = 0, meaning "this frame".
// Key repeats are not edges. Use this when the order of presses inside one
// frame matters (sequences, chords); the per-key queries above are unchanged.
struct KeyEdge {
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
    bool pressed = true;          // false: released
    std::uint64_t timestampNs = 0;
};
const std::vector<KeyEdge>& edges();
// SDL_GetTicksNS() when the last update() ran; 0 for the snapshot backend.
std::uint64_t frameTimestampNs();
} // namespace engine::Input
