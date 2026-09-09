# Cyberpunk Escape test seams

`games/raghav_game/CyberpunkEscape` now owns rendering, input reads, and game
state behind a small `main.cpp` callback bridge. It still needs an initialized
`engine::Engine`, so its state transitions are not yet directly unit-testable
without opening an SDL window.

Before adding Cyberpunk Escape unit tests, extract a game-local, window-free
model under `games/raghav_game/` (not under `engine/`). The model should own
only game rules and logical state. SDL event polling, drawing, textures, and the
shared engine loop remain outside it.

## Required seam

Introduce a game-owned type, for example `cyberpunk::LevelState`, with data for:

- player position, velocity, spawn position, and grounded state;
- static platform bounds;
- drone position, horizontal speed, and patrol endpoints;
- exit bounds; and
- phase: `Playing` or `Won`.

Its API should accept values rather than querying SDL directly, for example:

```cpp
void update(float dt, const PlayerIntent& input);
void reset();
bool hasWon() const;
const engine::Entity& player() const;
const engine::Entity& drone() const;
```

`PlayerIntent` should contain `moveLeft`, `moveRight`, and `jumpPressed`.
The SDL callback converts keyboard state into this struct, then passes it to
the level state. Rendering reads the resulting state. This makes the rules
testable without a renderer or window.

## Intended game tests after the seam exists

1. A jump is accepted only while grounded and applies exactly one upward jump
   velocity.
2. Holding a jump key after takeoff does not repeatedly reset upward velocity.
3. Falling onto a platform from above places the player on its top, clears
   downward velocity, and sets `grounded`.
4. Contact from a platform side or underside does not incorrectly count as a
   landing.
5. The drone reverses only at its patrol endpoints and stays within its patrol
   range.
6. Player-drone overlap resets player position, velocity, and grounded state to
   the documented spawn state.
7. Player-exit overlap changes the phase to `Won`; subsequent movement input
   does not resume ordinary play until an explicit reset.
8. Reset restores the original level state deterministically.

These tests deliberately describe the Milestone 1 game contract, not the
current scaffold's accidental behavior. They should be added as a separate
test target that links both `game_engine` and a window-free
`cyberpunk_escape_logic` library once that library exists.
