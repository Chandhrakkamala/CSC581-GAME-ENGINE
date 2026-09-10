# CSC 581 Game Engine Foundations

One reusable SDL3 engine supports separate individual games for each teammate.

## Structure

```text
engine/
  include/engine/   public, game-agnostic APIs
  src/              shared implementations
games/
  raghav_game/      Raghav's individual game
  chandhra_game/    Chandhra's individual game
```

Game-specific concepts stay under `games/`. The engine may understand entities, position, velocity, gravity, input, collision, and rendering scale, but not particular players, enemies, levels, or win conditions.

## Windows setup (MSYS2 MinGW64)

Run these commands in **MSYS2 MinGW x64**:

```bash
pacman -Syu
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-sdl3
```

Then, from the repository root:

```bash
cmake -S . -B build -G Ninja
cmake --build build
./build/raghav_game.exe
# or
./build/chandhra_game.exe
```

Ninja is used consistently so there is no ambiguity between `make` and `ninja`. `SDL3_image` should be added when PNG loading is implemented; the current rectangle-based games do not need it.

### Build from PowerShell

You do not have to work inside a Bash terminal after MSYS2 and the MinGW64 packages are installed. In each new PowerShell session, add the MinGW64 tools and runtime DLLs to `PATH`, then use the same CMake project:

```powershell
$env:Path = "C:\msys64\mingw64\bin;$env:Path"
cmake -S . -B build -G Ninja
cmake --build build
.\build\raghav_game.exe
# or
.\build\chandhra_game.exe
```

To make that path available automatically in future PowerShell sessions, add `C:\msys64\mingw64\bin` to your Windows user `Path`. The temporary command above is safer while setting up because it changes only the current terminal session.

Resize a window and press `P` to compare pixel and proportional scaling. In Relic Run, use `A`/`D` or the arrow keys to move, Space/`W`/Up to jump, `R` to reset, and Escape to quit.

## Milestone 1 map

- Core graphics and reusable game loop: `Engine.hpp`, `Engine.cpp`
- Generic entities: `Entity.hpp`, `Entity.cpp`
- Configurable gravity: `Physics.hpp`, `Physics.cpp`
- Keyboard-state input: `Input.hpp`, `Input.cpp`
- Generic AABB detection: `Collision.hpp`, `Collision.cpp`
- Pixel/proportional rendering: `Scaling.hpp`, `Scaling.cpp`

`raghav_game` is the rectangle-based Relic Run implementation. It is an original, finite Level 1-style platform room inspired by the structure of Dangerous Dave: collect the required golden relic from the high tier, avoid fire and a patrolling enemy, then reach the unlocked exit. Fifteen optional jewels are spread across five elevated tiers and increase the visible score, but are not required for completion. The room uses 20 deliberate brick and amber platforms. The penultimate tier has five balanced platforms, including a centered block and jewel platforms at both outer edges, while the tier below has four blocks that support the climb. One centered long amber shelf is reserved for the moving enemy. Reset restores the player, hazards, relic, exit, jewels, and score. A muted brick-red frame, amber stone platforms, and high-contrast simple shapes deliberately evoke an early arcade-platform presentation while keeping the game asset-free for Milestone 1. It demonstrates the required entity types, selective gravity, controls, landing, hazard reset, a finite ending, and scaling. `chandhra_game` remains a separate scaffold for Chandhra's individual game. Both still require the manual rubric checks before either is described as a complete individual submission.

## Attribution

Initial SDL3 setup concepts were adapted from the course-provided [CSC481-581-M1 repository](https://github.com/AlexanderCard/CSC481-581-M1). External assistance and assets must be attributed according to course policy.
