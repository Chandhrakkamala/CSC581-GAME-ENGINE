# Brick Breaker

Milestone 5, Section 4: a third game on the course engine. One level of Brick
Breaker (Breakout), single player. No image files: everything is drawn with
rectangles and lines.

- **A wall** of 8 rows x 14 bricks, drawn in the same style as the crypt wall in
  Vampire Survivors (colour, mortar lines, a lit top edge). The top two rows are
  tough: they take two hits and crack after the first. Higher rows score more
  (80 down to 10).
- **The ball** bounces off the walls, the ceiling, the bricks and the paddle.
  Where it lands on the paddle sets the new angle: the centre sends it straight
  up, the edges send it off at up to 60 degrees. It speeds up a little with every
  brick broken.
- **Power-ups** sometimes fall from broken bricks; catch them with the paddle:
  **G** wider paddle (10 s), **M** multi-ball (three balls), **S** slower ball (8 s).
- **3 lives.** A life is lost when the last ball falls past the paddle. You win
  by breaking every brick.

## Controls

The game opens on a start screen with these instructions, the brick points and
the power-ups; press **Enter** or **Space** to start (that press does not launch
the ball).

| Key | Action |
|---|---|
| A / D or Left / Right | move the paddle |
| Space | launch the ball |
| **A + D** (chord) | catch: the next ball that lands on the paddle sticks; Space relaunches it, angled by where it sits (6 s to use it, 8 s cooldown) |
| **A, A** / **D, D** (double tap) | paddle dash left / right (0.6 s cooldown) |
| P | pause |
| 1 / 2 / 3 | game speed 0.5x / 1x / 2x |
| R | restart |
| F2 | pool allocator statistics |
| Esc | quit |

The special moves are Milestone 5's Section 2: each is made of keys that
already do something alone (moving), and each does something no single key can.
The bottom right of the screen shows when they are ready.

## Build and run

From the project root (MSYS2 MinGW64):

```bash
cmake -S . -B build -G Ninja
cmake --build build --target chandhra_breaker
./build/chandhra_breaker.exe
```

Options: `--demo` (skips the start screen and plays itself), `--show-pools` (F2 panel open), `--seed <n>`
(power-up drops), and for screenshots `--frames <n> --capture shot.bmp`.

Tests (no window): `cd build && ctest -R breaker`.

## How it uses the engine

| Engine part | Used for |
|---|---|
| `engine::Engine` | window, game loop, game timeline (pause, speed) |
| `engine::Input` | keyboard state and ordered key edges |
| `engine::input::InputPatternSystem` | the launch tap, the catch chord and the dash sequences |
| `engine::event::InputEventSystem`, `EventManager` | every input as an `InputEvent`; broken bricks, caught power-ups, lost balls and the cleared wall as game events |
| `engine::memory::PoolAllocator` | every brick, ball, power-up and piece of debris |
| `engine::Collision::manifold` | ball bounces: which side of a brick was hit (the normal) and how far to push the ball back out (the depth) |
| `engine::Collision::overlaps` | the paddle and caught power-ups |
| `engine::Scaling` | drawing in the fixed 1280x720 view |

No engine code was changed for this game. It is the first of the games to use
`Collision::manifold` for collision *response*: Space Invaders only needed to
know whether two things touched, Brick Breaker needs to know how, to bounce.

Pools (press F2 to watch them):

| Pool | Capacity | Why |
|---|---|---|
| `PoolAllocator<Brick>` | 112, fixed | exactly one wall |
| `PoolAllocator<Ball>` | 2, grows by 2 up to 32, frees empty chunks | multi-ball without reserving the worst case |
| `PoolAllocator<PowerUp>` | 4, grows up to 64 | a few falling at once |
| `PoolAllocator<Debris>` | 64, grows up to 2048, frees empty chunks | bursts when bricks break |

## Physics

Each frame the ball moves in small sub-steps (at most 6 px), so even a fast ball
or a long frame cannot skip through a 24 px brick. In each sub-step it reflects
off the walls and ceiling; on the paddle the landing point sets the angle; on a
brick the engine's collision manifold gives the side that was hit and the
overlap, the ball is pushed back out and the matching half of its velocity is
reversed. Its speed is kept constant between speed-ups, and it is never allowed
to fly almost flat (which would make it crawl between the side walls).

## Files

| File | What |
|---|---|
| `BreakerEntities.hpp` | constants and the object structs |
| `BreakerGame.hpp/.cpp` | the rules and the ball physics (no drawing; tested by `tests/BreakerTests.cpp`) |
| `BreakerRender.hpp/.cpp` | drawing and the HUD |
| `BreakerMain.cpp` | window, loop, keys |
