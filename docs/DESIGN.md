# Game Engine and Individual Game Design

This is the living design document for the CSC 581 project. Update it when an architectural boundary, game rule, control, or Milestone 1 implementation decision changes.

The detailed execution plan, acceptance checks, and manual test matrix are maintained in [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md). This document records stable design decisions. The implementation plan records planned work and verification status.

## Current implementation status

As of 2026-09-09, the working tree contains an integrated rectangle-based Cyberpunk Escape implementation and shared-engine refinements. A full CMake configure and build passes, both `raghav_game` and `chandhra_game` link and remain running in smoke tests, and both CTest and the engine intent-test executable pass all 13 tests after the final cleanup. Cyberpunk Escape must still not be described as fully verified for Milestone 1 until the remaining interactive checks are completed by the user.

Verified shared foundation:

- Shared SDL initialization, a resizable 1920x1080 window, renderer ownership, frame loop, blue clear color, and shutdown.
- A generic rectangle entity with position, size, velocity, update, bounds, and rendering.
- Configurable, opt-in gravity functions.
- Keyboard-state polling with held and newly pressed queries.
- Generic AABB overlap detection.
- Pixel and proportional rectangle rendering modes.
- A Raghav scaffold that renders a player and ground, supports horizontal movement, and toggles scaling.

Implemented and build-verified in the integrated working tree:

- A `CyberpunkEscape` game class and small `main.cpp` callback bridge.
- Rectangle-based movement, grounded jumping, gravity, staircase platforms, drone patrol/reset, exit/win/restart, Escape handling, and `P` scaling behavior.
- Additional shared collision, input, scaling, and engine-lifecycle APIs.
- Thirteen passing intent-based engine tests and a game-test seam proposal.
- Cleanup that scales victory text with the selected rendering mode and propagates `Engine::run` failure through the game executable.

Still requiring user playtesting or follow-up:

- Game-logic test seams and tests for landing, reset, patrol, and win behavior.
- Interactive completion of the staircase route.
- No-double-jump behavior and collision feel.
- Drone-contact reset and exit win/restart behavior.
- Pixel/proportional scaling after resizing the window.
- Course-provided sprite integration after rectangle gameplay is correct.

## Project goals

1. Build one reusable SDL3 engine shared by both teammates.
2. Keep each individual game's rules and assets outside the engine.
3. Demonstrate all six CSC 581 Milestone 1 tasks in each individual game.
4. Prefer a small, finished, understandable level over a large unfinished game.

## Repository architecture

```text
engine/
  include/engine/   Public C++ interfaces used by games
  src/              Private implementations of shared systems
games/
  raghav_game/      Raghav's rules, level, entities, and assets
  chandhra_game/    Chandhra's rules, level, entities, and assets
docs/
  DESIGN.md         Architecture, game design, and decision record
```

The engine can know about entities, transforms, velocity, gravity, keyboard state, collision bounds, rendering, and scaling. It must not know about a cyborg, drone, spike, portal, level victory, or player damage. Those are game rules.

## Shared engine systems

- `Engine`: owns SDL initialization, window, renderer, loop, and shutdown.
- `Entity`: provides generic position, size, velocity, bounds, update, and rendering behavior.
- `Physics`: stores configurable gravity and applies it selectively.
- `Input`: polls `SDL_GetKeyboardState` and exposes held and newly pressed states.
- `Collision`: reports whether two axis-aligned entity bounds overlap.
- `Scaling`: maps logical 1920x1080 coordinates into pixel or proportional display coordinates.

Collision detection belongs to the engine. Collision responses such as landing, taking damage, resetting, or winning belong to each game.

## Milestone 1 traceability

### Task 1: Core graphics

The shared engine initializes SDL3, creates a resizable 1920x1080 window and renderer, clears to blue, calls game update/render callbacks, presents the frame, and shuts down cleanly. Each individual game starts the shared engine and supplies playable behavior.

### Task 2: Entities

The engine provides a generic `Entity`. Each game must demonstrate a static entity, player-controlled entity, and continuously auto-moving entity.

### Task 3: Physics

Gravity is configurable and opt-in per entity. Raghav's player receives gravity. Static platforms and the patrol drone do not.

### Task 4: Input

Gameplay input uses keyboard-state polling, not key events. Held input controls walking. Newly pressed input controls one-shot actions such as jump and scaling toggle.

### Task 5: Collision

The engine provides generic AABB overlap detection. Raghav's game must resolve platform landing and respond to player-drone contact. Directional platform resolution must use the previous player position to avoid treating side or underside contact as landing.

### Task 6: Scaling

`P` toggles pixel and proportional modes. The demonstration requires resizing the window so the difference is visible. Position and dimensions scale together.

## Raghav game: Cyberpunk Escape

### One-sentence pitch

A cyborg crosses a finite damaged space station, jumps across antigravity machinery, avoids a patrolling security drone, and reaches an exit beacon.

### Why this game

- Walking and jumping make gravity natural rather than bolted on.
- A finite authored level has a clear ending.
- Platforms and a patrol naturally demonstrate required entities and collision responses.
- The course sprite selector's Cyberpunk theme includes a Cyborg, Drone, Antigrav Engine, Antigrav Cart, and layered backgrounds.
- Later milestones can add gliding, low-gravity zones, moving platforms, animation states, events, and cached resources without changing the core premise.

### Milestone 1 room

```text
                                          exit beacon
                                               []

                                  platform       exit
                                  =========       []

                       platform       drone
                       =========      < o >

            platform
            =========

 player
   []
==========================================================
```

### Controls

- `A` or Left Arrow: walk left
- `D` or Right Arrow: walk right
- Space or `W`: jump when grounded
- `P`: toggle scaling mode
- `R`: reset level
- Escape or window close: quit

### Required objects and responses

- Static: ground and elevated platform.
- Controllable: cyborg player.
- Auto-moving: drone patrolling between two fixed points.
- Gravity: applied to the player only.
- Player-platform collision: place player on the contacted surface and cancel downward velocity.
- Player-drone collision: reset player to spawn.
- Player-exit collision: enter a completed state and visibly indicate victory.

### Definition of a finished Milestone 1 game

1. The player can move and jump reliably.
2. The player cannot sink into or teleport through platforms during ordinary play.
3. The drone patrols continuously without player input.
4. Drone contact resets the player.
5. Reaching the exit ends the level visibly.
6. Scaling toggles once per key press and is visibly different after resizing.
7. Both the game and shared engine build from a clean checkout.
8. Documentation maps every rubric task to concrete engine and game code.

## Deferred ideas

These are not part of the first implementation:

- Gliding or slow fall
- Low-gravity and wind zones
- Random enemies
- Multiple rooms and camera scrolling
- Sound and music
- Combat or shooting
- Procedural levels

Random enemies should initially mean selecting from safe authored spawn points with a fixed seed. Unrestricted random placement can create unfair or impossible levels.

## Sprite and asset plan

Use colored rectangles until movement, collision, ending, and scaling are correct. Then use course-provided assets from the CSC 481/581 Sprite Selector.

Recommended Cyberpunk assets:

- Character: Cyborg
- Enemy: Drone
- Platforms: Antigrav Engine and Antigrav Cart
- Background: Backdrop A, Back A, Mid A, and Front A as appropriate

Before integrating a sprite, record its source, file name, frame dimensions, sheet layout, and any required attribution. Add `SDL3_image` only when PNG loading is introduced.

## Reference implementation review

The uploaded `game-engine-foundations.zip` is a useful prototype. It contains a reusable engine class, generic entity, configurable gravity, keyboard polling, AABB collision, a controllable player, static ground, and patrolling object.

Do not copy it over the current repository wholesale. Compared with the current architecture, it lacks Task 6, has no one-frame input transition API, has no finite exit or victory state, and resolves every player-ground overlap as a landing regardless of collision direction. Reuse its simple demonstration ideas while implementing against the current shared engine interfaces.

## Development workflow

1. Work on `dev` or a short-lived branch based on `dev`.
2. Keep commits focused and buildable.
3. Open a pull request into `main`.
4. Have the other teammate build and run both executables before merging.
5. Update this document when design decisions change.

For the full game implementation, use the agreed workflow: a lead Sol orchestrator owns the plan, architecture decisions, difficult integration, and final verification. Terra implementation agents receive small non-overlapping tasks. A separate Terra test agent writes tests from the intended behavior and rubric, not from the implementation. A Terra cleanup agent performs a final simplification and consistency pass. A second independent Sol agent maintains this design record while the implementation agents run and records only verified status changes. Detailed sequencing and ownership are in [IMPLEMENTATION_PLAN.md](IMPLEMENTATION_PLAN.md).

## Environment reference

Validated Windows toolchain:

```text
MSYS2 MinGW64
GCC 16.2.0
CMake 4.4.3
Ninja 1.13.2
SDL3 3.4.16
```

Detected WSL environment:

```text
WSL 2
Ubuntu 22.04.5 LTS
GCC 11.4.0
CMake 3.22.1
Ninja not installed
SDL3 not installed
```

The validated project build currently uses the Windows MSYS2 MinGW64 toolchain. WSL is not yet configured to build this project.

## Decision log

- Use `engine/` and `games/` to make the team-engine and individual-game boundary explicit.
- Build the shared engine as a library and each game as a separate executable.
- Use Ninja consistently for local builds.
- Keep rectangle rendering until gameplay systems are correct.
- Build Raghav's game as a finite platformer with the working title `Cyberpunk Escape` for now.
- Use a course-provided Cyberpunk sprite set if it fits after mechanical validation.
