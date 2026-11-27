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
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-sdl3 mingw-w64-x86_64-sdl3-image
# Project 2 networking:
pacman -S --needed mingw-w64-x86_64-zeromq mingw-w64-x86_64-cppzmq mingw-w64-x86_64-pkgconf
```

Without ZeroMQ installed, configure with `-DENGINE_WITH_NETWORKING=OFF`: the engine, scaling demo, and offline Relic Run still build. Multiplayer targets and Vampire Survivors are skipped.

Then, from the repository root:

```bash
cmake -S . -B build -G Ninja
cmake --build build
./build/raghav_game.exe
# or
./build/chandhra_game.exe
```

Ninja is used consistently so there is no ambiguity between `make` and `ninja`. The full build also requires `SDL3_image` for Vampire Survivors sprites. Relic Run uses rectangles and has no external art assets.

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

Resize a window and press `O` to compare pixel and proportional scaling. In Relic Run, use `A`/`D` or the arrow keys to move, Space/`W`/Up to jump, `R` to reset, and Escape to quit.

## Milestone 1 map

- Core graphics and reusable game loop: `Engine.hpp`, `Engine.cpp`
- Generic entities: `Entity.hpp`, `Entity.cpp`
- Configurable gravity: `Physics.hpp`, `Physics.cpp`
- Keyboard-state input: `Input.hpp`, `Input.cpp`
- Generic AABB detection: `Collision.hpp`, `Collision.cpp`
- Pixel/proportional rendering: `Scaling.hpp`, `Scaling.cpp`

`raghav_game` is Relic Run, a two-screen platform game. Cross the pit on the horizontal shuttle, ride the vertical lift, collect the golden relic on the far-right tier, and return to the left exit. Fifteen jewels are optional. Death or R resets your own progress; shared mover phases continue. Four hidden spawns and a hidden pit death zone are represented by scene objects. F2 outlines hidden objects for inspection. The game uses existing colored rectangles and no external art assets.

Milestone 3 stores objects in typed component maps under `engine/object/`. `RelicRunWorld` owns simulation and rules; `RelicRun` handles SDL input/rendering. Clients and server construct matching level definitions and exchange dynamic state by ID. The server owns shared movers; each client owns its player and personal progress.

After collecting the relic and reaching the left exit, a completion screen shows the jewel count. Press R to restart or Escape to quit. Run `ctest --test-dir build --output-on-failure` after building; the presentation regression checks completion/restart in both scaling modes at three window sizes without opening a window.

Benchmark commands, timing limitations, and measured results are in [the benchmark notes](benchmarks/README.md). Committed performance evidence is under `docs/milestone3-evidence/experiments/`. Local planning guides and routine execution logs are outside this commit.

## Relic Run (multiplayer)

`raghav_game` remains the offline game. The networked individual game has a
separate SDL client and a headless server. Its explorers travel through the
same level; the server owns a horizontal shuttle, a vertical lift, and the patrol enemy. Each
player's jewels, relic, and exit progress belong to that player's own run.

| Mode | Server terminal | Each client terminal |
|---|---|---|
| Client-server | `./build/raghav_server.exe` | `./build/raghav_multiplayer.exe` |
| Hybrid peer-to-peer | `./build/raghav_server.exe --p2p` | `./build/raghav_multiplayer.exe --p2p` |

Both endpoints default to text. To use binary snapshots, pass `--format binary` to the server and every client. Mode, codec, and level version must match.

Open four client processes for the Milestone 3 demonstration. A fifth client is covered by the transport tests. Controls: A/D or
arrows move, Space/W/Up jump, R resets your run, P pauses your game time,
1/2/3 select 0.5x/1x/2x, O changes render scaling, and Escape quits.
The multiplayer client uses two frame tasks: local gameplay on the main
thread and network snapshot retrieval on a worker. The engine's network
session runs on its own background thread.

For two laptops on the same network, run the server on one laptop, then launch
each client with `--host SERVER_IP`. In hybrid peer mode, also give each client
`--advertise THIS_LAPTOP_IP`; `localhost` only works when all peers are on the
same laptop. Both laptops must build the same commit, use the same network
mode, and allow the server and peer TCP ports through the private-network
firewall. The default ports are listed below. A single server can host clients
from both laptops; do not start two servers on the same ports.

## Project 2: Time and Networking Foundations

Everything is in the shared engine. A small demo (`demo/`) shows every section working; the individual games can adopt the same engine pieces.

### Running the demo (client-server)

Start the server first, then any number of clients, each in its own MinGW64 terminal. Clients can be started or closed at any time.

```bash
./build/net_demo_server.exe      # terminal 1: headless server (Ctrl+C to stop)
./build/net_demo_client.exe      # terminals 2, 3, 4...: one window per player
```

Controls: A/D or arrows move, Space/W jump, **P** pause, **1/2/3** speed 0.5x/1x/2x, O pixel/proportional scaling, Esc quit. The top-left HUD shows the client id, states sent per second, speed, and game time.

To play across laptops on the same network, start clients with `--host <server IP>` (find it with `ipconfig` on the server laptop). On first launch Windows may ask whether to allow network access; allowing private networks is enough.

### Section 1: Measuring and Representing Time

Real time comes from the operating system's high-resolution counter (QueryPerformanceCounter on Windows), converted to nanoseconds with overflow-safe math, so it means the same on every device and will not wrap for ~292 years. The `Timeline` class follows Lecture 06: each timeline is anchored to a clock or another timeline, counts in whole tics, pauses and unpauses without losing position, and locks a mutex in every function. The engine owns a real-time timeline and a game timeline (microseconds; tic 1000 = 1x, 500 = 2x, 2000 = 0.5x) and passes game-time deltas to `update(dt)`, so anything that moves by velocity * dt pauses and changes speed without changes to any object. Changing speed rebases the timeline, so time never jumps. Frame spikes are handled with clamping, an optional moving average, and frame rate governing.

Files: `engine/time/Clock`, `Timeline`, `FrameTiming`, `Sleep` (precise short sleeps on Windows, where ordinary sleeps can round up to ~15.6 ms). Engine API: `pause()`, `unpause()`, `togglePause()`, `setTimeScale()`, `gameTimeline()`.

### Section 2: Client-Server

A headless `GameServer` (no SDL window, run by `HeadlessLoop`) coordinates any number of SDL clients, each a separate process. A new client joins through the join socket and receives an id and its own port; it sends its character's state to the server, and the server publishes a snapshot of every player and platform to all clients, so moving on one client moves that character on every screen. Each message carries enough information (kind, position, size, velocity, color, plus a game-defined `extra` field) to reconstruct the object on the other end. Clients that leave or stop responding are removed.

Files: `engine/net/GameServer`, `NetworkSession` (`makeClientSession`), `Message`, `Protocol`.

### Section 3: Multithreaded Loop Architecture

`FrameScheduler` runs the update work of each frame on several threads in parallel (fork-join), split by subsystem, and waits for all of them before rendering, so drawing never sees half-updated data. It is built on the course's ThreadExample pattern (mutex plus condition variable), waiting on a frame counter so a notification is never missed. Shared data uses mutex-protected getters and setters (`Guarded<T>`). In the demo, the main thread runs the world task (network state, platforms) and a worker runs keyboard input and character changes; SDL calls stay on the main thread. Networking runs on its own separate thread.

Files: `engine/thread/FrameScheduler`, `Guarded`.

### Section 4: Asynchronicity

The server gives every client its own thread and its own REQ/REP socket (no ROUTER/DEALER), so a slow client only makes its own thread wait. Each client sends its state once per 16 ms of its own game time on a drift-free schedule: at 2x it sends twice as often, at 0.5x half as often, and while paused only heartbeats that keep it connected. Moving platforms are computed on the server's timeline, so they are in the same place for every client no matter how fast any client runs. Undelivered state is re-sent, and the server opens each client's port before replying to its join. Heartbeats carry the latest state, and games can call `sendNow()` for important changes, so a paused client (which sends nothing on its game-time schedule) still reports that it paused.

Files: `engine/net/GameServer` (client threads), `ClientSession`.

### Section 5: Peer-to-Peer

Two options are implemented. In both, player data goes directly between peers: each peer publishes its own character on its own socket and subscribes to every other peer, and re-publishes its state every 0.5 s so late joiners still see it. Peers use the same `NetworkSession` interface as clients, so game code is identical in every architecture.

**Option 1: hybrid (with a server).** The server hands out ids, shares the list of peers, and keeps authority over shared objects such as the moving platforms. Peers also send their own state to the server (20 times per second) so server-owned objects can react to players, for example enemies that chase the nearest player; the server uses these states in its simulation but never relays them.

```bash
./build/net_demo_server.exe --p2p       # terminal 1
./build/net_demo_client.exe --p2p       # terminals 2, 3, 4...
```

**Option 2: no central authority (serverless).** The server only works as an address book, so peers can find each other; it governs nothing in the game and receives no game data (peers send it only heartbeats). Each peer computes the moving platforms itself from a shared world clock that the peers agree on by exchanging timestamps, so no one owns the platforms.

```bash
./build/net_demo_server.exe --lobby-only                            # terminal 1: address book only
./build/net_demo_client.exe --decentralized                         # terminal 2: starts the world
./build/net_demo_client.exe --decentralized --clock-skew-ms 500     # terminal 3: clock 0.5 s off, still agrees after sync
./build/net_demo_client.exe --decentralized --clock-skew-ms 500 --no-sync   # optional: shows the platforms disagreeing without sync
```

Across laptops, peers also need `--advertise <this laptop's IP>` so the others can connect to them, for example `--p2p --host 192.168.1.20 --advertise 192.168.1.35`. To remove option 2 from the build, configure with `-DENGINE_DECENTRALIZED_P2P=OFF`.

Files: `engine/net/NetworkSession` (`makePeerSession`), `PeerSession`, `WorldClock` (option 2 only).

### Tests

```bash
cd build && ctest --output-on-failure
```

`project2_engine_tests` checks timelines (pause, 0.5x/1x/2x, anchoring, no jumps), overflow-safe clock conversion, frame smoothing, the fork-join scheduler, and message encoding. `project2_network_tests` starts a real server and clients over localhost TCP for all three modes, and prints the measured send rates and platform agreement.

### Ports

5555 join, 5556 server publish, 5600+id per-client channel, 5700+id peer publish, 5800+id peer clock sync. Only one server can run at a time with the default ports.

## Vampire Survivors (multiplayer)

`chandhra_game` is Chandhra's individual game for Project 2. Every player is a survivor in the same graveyard and sees every other survivor. Two shared bats chase the nearest player who is alive and not paused. Being caught ends that player's game: they lose control, their survivor stays where it was caught (tinted red for everyone), and only their own screen turns red. The others keep playing. There is no text on screen; a caught player's survival time is printed in their terminal.

| Mode | Server | Each player |
|---|---|---|
| Client-server (Sections 2, 4) | `./build/chandhra_server.exe` | `./build/chandhra_game.exe` |
| Hybrid peer-to-peer (Section 5, option 1) | `./build/chandhra_server.exe --p2p` | `./build/chandhra_game.exe --p2p` |
| Single player, no server | none | `./build/chandhra_game.exe --offline` |

Across laptops, add `--host <server IP>` (and `--advertise <this laptop's IP>` in peer mode). Controls: WASD/arrows move, Space hop, **P** pause, **1/2/3** speed 0.5x/1x/2x, O scaling, Esc quit.

How the sections appear in the game:

- **Section 1:** the survivor, hop, and bat wings move by game-time dt, so P and 1/2/3 (through the Homework 1 input system) change them without touching any object. Two local timelines: the survival timer (anchored to real time and paused with the game, so a faster player cannot earn time faster against the shared bats) and the caught timeline (anchored to game time, starting at the moment of death), which fades the caught player's screen to red.
- **Section 2:** the headless `chandhra_server` uses the engine's `GameServer` and plugs in the bat simulation through its simulation hook; each client is one player.
- **Section 3:** each frame runs two tasks in parallel with `FrameScheduler`: the world (bats, other players) on the main thread, and keyboard input with survivor movement on a worker.
- **Section 4:** each client's messages follow its own game time, while the bats follow the server's timeline and move at the same speed for everyone. Bats ignore paused players; the game calls `sendNow()` on pause, un-pause, and caught, so the server learns at once.
- **Section 5 (option 1):** survivors go directly between peers; the server still runs the bats, using the positions peers send it.

Files: `games/chandhra_game/VampireWorld` (rules shared by client and server: level, player status, bat AI), `VampireEntities.hpp` (sprites), `VampireSurvivors.cpp` (client), `VampireServer.cpp` (server). Tests: `vampire_world_tests`.

Sprites: survivors use the Nyx idle sheet (`darkworld_enemy_nyx_idle.png`, 8 frames) and the two enemies use the Bigfella idle sheet (`darkworld_enemy_bigfella_idle.png`, 3 frames), from the CSC481 sprite selector, in `games/chandhra_game/assets/` (the build copies them next to the executable). Empty space around each character is trimmed automatically, and the animation runs on game time, so it pauses and follows the speed keys. They are loaded with SDL3_image: `pacman -S --needed mingw-w64-x86_64-sdl3-image`. When sending the game to another machine, include the `assets` folder.

## Attribution

Initial SDL3 setup concepts were adapted from the course-provided [CSC481-581-M1 repository](https://github.com/AlexanderCard/CSC481-581-M1). External assistance and assets must be attributed according to course policy.

Project 2 used the following course-provided materials:

- **[ThreadExample.cpp](https://moodle-courses2527.wolfware.ncsu.edu/pluginfile.php/2041047/mod_resource/content/1/ThreadExample.cpp)** (Moodle): the multithreaded game loop (`engine/thread/FrameScheduler`) was built using this as its reference. It follows the same pattern of threads sharing a `std::mutex` and `std::condition_variable`, with short locked sections, `notify_all()`/`wait()` coordination, and `join()` on shutdown. It extends the example to run every frame and uses the predicate form of `wait()`, so a notification sent before a thread starts waiting is not missed.
- **[CSC481-581-M4](https://github.com/AlexanderCard/CSC481-581-M4)** (networking): used as the reference for the networking module. The REQ/REP (client to server) and PUB/SUB (server to clients) patterns, the join and publish ports 5555/5556, cppzmq socket usage, and the CMake discovery of ZeroMQ (libzmq through pkg-config, locating `zmq.hpp`) follow this starter.
- **[CSC481-581-M5](https://github.com/AlexanderCard/CSC481-581-M5)** (time management): consulted as a reference; no code was used directly. The engine's `Timeline` follows the design in Lecture 06 (anchor, tic, pause, mutex). The M5 clock demo, which accumulates scaled frame deltas, showed why changing speed must not recompute time from the start, which informed the jump-free tic change (`Timeline::changeTic`).
- **[CSC481-581-M6](https://github.com/AlexanderCard/CSC481-581-M6)** (multithreading): used for practice with multithreading (atomics, a job system, a networking thread); no code from it is used directly in the engine.

The Relic Run multiplayer integration, its run instructions, and the mid-tic
timeline correction were developed with OpenAI Codex assistance. Review and
test generated changes before submission, and retain required attribution.

## Milestone 5 engine additions

Design and rationale: `docs/MILESTONE5_ENGINE_DESIGN.md`.

**Memory** (`engine/include/engine/memory/`)

```cpp
#include "engine/memory/ObjectAllocator.hpp"
using Bullets = engine::memory::ObjectAllocator<Bullet>;
using engine::memory::PoolOptions;

Bullets bullets(Bullets::Mode::Pool, 256);                          // type + count, reserved now (fixed)
Bullets sparks(Bullets::Mode::Pool, 128, PoolOptions::chunked(2048, true)); // grows to 2048, frees empty chunks
Bullets plain(Bullets::Mode::Heap);                                 // new/delete, same API

Bullet* b = bullets.create(x, y, vx, vy);   // nullptr if a fixed pool is full
bullets.forEach([&](Bullet& b) { b.update(dt); if (b.dead) bullets.destroy(&b); });
```

- `PoolAllocator<T>`: per-type pool, aligned chunks, per-chunk free lists, optional chunked growth with a
  maximum and empty-chunk reclamation, generation-checked `PoolHandle`s.
- `ObjectAllocator<T>`: wrapper choosing pool or heap; `Overflow::FallbackToHeap` for a full fixed pool.
- `StackAllocator`: `alloc / getMarker / freeToMarker / clear` for per-frame or per-level scratch memory.
- `Alignment.hpp`: `alignUp`, `allocateAligned`, `freeAligned`.

**Input chords and sequences** (`engine/include/engine/input/InputPatterns.hpp`)

```cpp
engine::input::InputPatternSystem patterns;
patterns.bindTap(SDL_SCANCODE_SPACE, "fire");
patterns.bindChord({{SDL_SCANCODE_A, SDL_SCANCODE_D}, "dash", 150'000, engine::input::ChordPolicy::Defer});
patterns.bindSequence({{SDL_SCANCODE_D, SDL_SCANCODE_D}, "dash_right", 250'000});
// every frame, on the main thread, after Input::update():
patterns.update(inputEvents, events, app.gameTimeline().getTime(), app.timeScale());
// -> inputEvents.trigger(action) -> event::InputEvent{playerId, action, 1}
```

`engine::Input` also exposes `edges()` (this frame's key presses/releases in arrival order, with SDL
timestamps); `InputEventSystem` gained `trigger()` for one-shot actions. Existing calls are unchanged.

Tests: `memory_tests`, `input_pattern_tests`. Benchmark: `./build/allocator_benchmark [frames] [capacity] [trials]`
(CSV: heap vs fixed pool vs chunked pool).

**Writeup helpers** (Python standard library only)

```bash
# Allocator benchmark: runs build-release/allocator_benchmark, averages trials,
# writes benchmarks/results/allocator/{summary.md, summary.csv, raw.csv, chart_<capacity>.svg}
python benchmarks/run_allocator_benchmark.py --trials 5 --capacity 1024 4096

# Code reuse between games (line diff, with and without the shared engine)
python tools/compare_code.py first=games/chandhra_game second=games/<second_game> third=games/<third_game> \
       --out docs/code_reuse.md
```
