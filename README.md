# CSC 581 – Game Engine Foundations

A reusable, modular 2D game engine built with **SDL3**, designed so that a shared "engine core" can support multiple independent game implementations built by different team members.

## Credits / Attribution

This project's initial file structure and starter boilerplate (SDL3 window/renderer setup, sprite-sheet animation loop, CMake configuration) were adapted from the course-provided repository:

**[AlexanderCard/CSC481-581-M1](https://github.com/AlexanderCard/CSC481-581-M1/tree/main)**

That repository's starter code (the SDL3 initialization pattern, the `CMakeLists.txt` baseline, and the sprite-sheet animation example) was used as the foundation. The engine was then extended significantly beyond the original scope — generalized into a reusable set of systems (entity management, physics, input, collision, scaling) intended to be shared across multiple team members' individual game components, rather than a single hard-coded demo.

## Architecture

The project is split into two layers:

### 1. Engine Core (shared, generic — not tied to any specific game)

Located in `src/`, these files contain **no game-specific logic or assets**. They provide generic building blocks that any team member's game can use without modification:

| File | Responsibility |
|---|---|
| `Entity.h` | Generic game object: position, size, velocity, texture, and rendering logic. Doesn't know or care what the entity *represents*. |
| `Physics.h` / `Physics.cpp` | Gravity system. Strength is configurable at runtime (`Physics::setGravity(value)`), not hard-coded. |
| `Input.h` / `Input.cpp` | Wraps `SDL_GetKeyboardState` behind a simple interface (`Input::isKeyPressed(...)`, `Input::isKeyJustPressed(...)`), so game code never touches raw SDL input calls. |
| `Collision.h` / `Collision.cpp` | Generic AABB (bounding-box) collision check between any two entities, built on SDL's `SDL_GetRectIntersectionFloat`. |
| `Scaling.h` / `Scaling.cpp` | Toggleable rendering scale modes — constant pixel-size vs. proportional (window-relative) — switchable via a key press. |
| `SpatialGrid.h` | Optional broad-phase collision optimization (spatial hashing) for scenes with many entities, to avoid O(n²) pairwise checks. |
| `main.cpp` | Engine bootstrap only: initializes SDL, creates the window/renderer, runs the main loop, clears the screen. Contains **no references to any specific game's assets or logic.** |

### 2. Game Implementations (individual, per team member)

Each team member's actual game/component is expected to live in its **own file**, built entirely on top of the engine core above — without modifying any engine file. A game implementation:

- Uses `Entity` to represent its own objects (player, obstacles, etc.)
- Calls into `Physics`, `Input`, `Collision`, and `Scaling` exactly as any other consumer of the engine would
- Loads its own textures/assets independently of the engine core
- Can be swapped in or out of `main.cpp` without touching engine internals

This separation means multiple team members can build distinct games or components in parallel, sharing one common, tested engine core, without merge conflicts on shared systems or one person's assets/logic being baked into another's build.

## Built With

- **[SDL3](https://www.libsdl.org/)** — window creation, rendering, input, and event handling
- **[SDL3_image](https://github.com/libsdl-org/SDL_image)** — PNG texture loading (`IMG_LoadTexture`)
- **CMake** — cross-platform build configuration
- **MinGW-w64 / GCC** (via [MSYS2](https://www.msys2.org/)) — Windows compiler toolchain used for this build

## Prerequisites (Windows / MSYS2)

Install [MSYS2](https://www.msys2.org/), then from the **MSYS2 MinGW x64** shell:

```bash
pacman -Syu
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake make
pacman -S mingw-w64-x86_64-sdl3
pacman -S mingw-w64-x86_64-sdl3-image
```

> Note: the pacman package name uses hyphens (`sdl3-image`), even though the C++ header/library itself is referenced as `SDL3_image` in code.

## Building

```bash
git clone <this-repo-url>
cd CSC581-GAME-ENGINE
mkdir build && cd build
cmake -G "MSYS Makefiles" ..
ninja        # or: make
```

## Running

```bash
./main
```

This opens a window and runs the main engine loop. Currently `main.cpp` demonstrates the core graphics setup (Task 1) in isolation — clearing the screen to a dark navy color each frame. Engine systems (`Entity`, `Physics`, `Input`, `Collision`, `Scaling`) are implemented and ready to be wired into individual game scenes as development continues.

## Project Structure

```
CSC581-GAME-ENGINE/
├── CMakeLists.txt
├── README.md
├── media/              # image assets used by individual game implementations
├── build/              # generated build files (not committed)
└── src/
    ├── main.cpp        # engine bootstrap (generic, no game-specific code)
    ├── Entity.h
    ├── Physics.h / Physics.cpp
    ├── Input.h / Input.cpp
    ├── Collision.h / Collision.cpp
    ├── Scaling.h / Scaling.cpp
    └── SpatialGrid.h
```
