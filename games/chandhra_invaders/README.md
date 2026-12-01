# Space Invaders: Nyx vs the Bigfellas

Milestone 5, Section 3: a second game on the course engine that is not a
platformer. One level of Space Invaders, single player.

- **You** are Nyx the cat, the one shooter, moving along the bottom.
- **The aliens** are Bigfellas in 5 rows of 11, tinted per row (top row 30
  points, middle rows 20, bottom rows 10). The formation steps sideways, drops
  at the screen edge and speeds up as aliens die. The lowest alien of a column
  shoots back.
- **Four bunkers** made of small blocks chip away under fire from both sides,
  and under marching aliens.
- **3 lives.** You win when every alien is destroyed; you lose when the aliens
  reach your line or you run out of lives.

## Controls

The game opens on a start screen with these instructions and the alien point
values; press **Enter** or **Space** to start (that press does not fire).

| Key | Action |
|---|---|
| A / D or Left / Right | move |
| Space | fire (one shot on screen at a time, like the original) |
| **A + D** (chord) | shield for 2 s (5 s cooldown) |
| **A + D + Space** (chord) | spread shot: three bullets in a fan (2.5 s cooldown) |
| **A, A** / **D, D** (double tap) | dash left / right (0.6 s cooldown) |
| P | pause |
| 1 / 2 / 3 | game speed 0.5x / 1x / 2x |
| R | restart |
| F2 | pool allocator statistics |
| Esc | quit |

The special moves are Milestone 5's Section 2: each is made of keys that
already do something alone (moving, firing), and each does something no single
key can. The bottom right of the screen shows when they are ready.

## Build and run

From the project root (MSYS2 MinGW64; needs SDL3_image, as Vampire Survivors does):

```bash
cmake -S . -B build -G Ninja
cmake --build build --target chandhra_invaders
./build/chandhra_invaders.exe
```

Options: `--demo` (skips the start screen and plays itself, using every special move), `--show-pools`
(F2 panel open), `--seed <n>` (alien fire pattern), and for screenshots
`--frames <n> --capture shot.bmp`.

Tests (no window): `cd build && ctest -R invaders`.

## How it uses the engine

| Engine part | Used for |
|---|---|
| `engine::Engine` | window, game loop, game timeline (pause, speed) |
| `engine::Input` | keyboard state and ordered key edges |
| `engine::input::InputPatternSystem` | taps, the two chords and the dash sequences |
| `engine::event::InputEventSystem`, `EventManager` | every input as an `InputEvent`; kills, hits and the end of the wave as game events |
| `engine::memory::PoolAllocator` | every alien, bullet, bunker block and explosion |
| `engine::Collision::overlaps` | all hit tests |
| `engine::Scaling` | drawing in the fixed 1280x720 view |

No engine code was changed for this game. The sprite sheets are drawn by the
game's own `InvadersSprite` class (see `docs/MILESTONE5_ENGINE_DESIGN.md`, section 3).
Pools (press F2 to watch them):

| Pool | Capacity | Why |
|---|---|---|
| `PoolAllocator<Alien>` | 55, fixed | exactly one formation |
| `PoolAllocator<Bullet>` | 16, grows in chunks of 16 up to 256 | heavy fire (spread shots) without reserving the worst case |
| `PoolAllocator<BunkerBlock>` | 384, fixed | exactly four bunkers |
| `PoolAllocator<Explosion>` | 16, grows up to 512, frees empty chunks | short bursts of many explosions |

## Files

| File | What |
|---|---|
| `InvadersEntities.hpp` | constants and the object structs |
| `InvadersGame.hpp/.cpp` | the rules (no drawing; tested by `tests/InvadersTests.cpp`) |
| `InvadersRender.hpp/.cpp` | drawing and the HUD |
| `InvadersSprite.hpp/.cpp` | sprite sheets: frames, trimming, tint, flip, glow |
| `InvadersMain.cpp` | window, loop, keys |
| `assets/` | the two sprite sheets (see `assets/README.md`) |
