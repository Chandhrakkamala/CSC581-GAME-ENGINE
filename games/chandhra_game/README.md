# Vampire Survivors (Milestone 3) - Chandhra's individual game

A top-down survival game on the team engine. Every player is a survivor on a
graveyard lawn that is twice as wide as the screen; the view scrolls when you
reach the hidden boundaries near its edges.
Two shared bats chase the nearest player. Two holes in the lawn are the death
zones: clear them with a running hop or walk around them. A sliding block
pushes you aside, and a spinning stick must be hopped over.

## Run

| Mode | Server | Each player |
|---|---|---|
| Client-server | `./build/chandhra_server.exe` | `./build/chandhra_game.exe` |
| Hybrid peer-to-peer | `./build/chandhra_server.exe --p2p` | `./build/chandhra_game.exe --p2p` |
| Single player | none | `./build/chandhra_game.exe --offline` |

Add `--format binary` to the server and every client for binary snapshots.
Across laptops add `--host <server IP>` (and `--advertise <this laptop's IP>` in
peer mode). Up to four players start on four different spawn points.

Controls: WASD/arrows move, **Space** hops (the jump; hold a direction to leap the pit),
**P** pause, **1/2/3** speed 0.5x/1x/2x, **O** scaling mode, **F2** outline the
hidden spawn points (green), death zones (red) and scroll boundaries (blue), **Esc** quit.
`--show-hidden` starts with that overlay on (for screenshots).

## Part 2 requirements

| Requirement | In this game | Code |
|---|---|---|
| Player characters | Survivor moved by keyboard in 8 directions, Space hops | `VampireWorld::step` |
| 3 static platforms | Tombstone (64x78 grey, carved cross), crypt wall (360x48 brown brick), mausoleum (180x180 purple blocks with a doorway); patterns come from the game `Texture` component | `buildGraveyard` |
| 2 movement patterns | Sliding block (horizontal, engine `MovementPath`): solid, blocks and pushes you. Spinning stick (circular, game `SpinningStick`): a bar on a post turning every 6 s; hop over it or go back to your spawn. | `buildGraveyard`, `advanceMovers`, `pushByObstacles`, `SpinningStick::hits` |
| Hidden spawn points | Four, one per player; `Transform` + `SpawnPoint`, no `Renderable` | `buildGraveyard`, `respawn` |
| 2 hidden death zones | The pit (300x300, middle) sends you to your own spawn; the open grave (220x160, start side) sends you to its designated spawn (spawn 1). Both have grass on all sides; a running hop (direction + Space, ~400 px) clears them. Trigger `Collider` + `DeathZone{destination}`, drawn by a separate `Ground` decoration | `deathZoneAt`, `step` |
| Side-scrolling | Two hidden boundary objects (`Transform` + `ScrollBoundary`, no `Renderable`) cover the outer 30% of the view on each side. When the survivor collides with one, the engine `Camera` translates sideways by the overlap, so objects ahead scroll into view and those behind scroll out. Each client has its own camera and boundaries. | `VampireWorld::updateScroll` |

Bats: a bat that touches you also sends you to your spawn point; you then
flicker for 1.5 s and the bats ignore you.

## How it uses the engine

- The world is an `engine::object::Scene`. Game components (`SpawnPoint`,
  `DeathZone`, `Ground`, `Texture`, `MovingObstacle`, `SpinningStick`, `Survivor`, `Bat`,
  `SpriteVisual`, ...) are defined in `VampireWorld.hpp` without changing the engine.
- Client and server build the same level (`kLevelVersion`, checked at join).
  The server publishes the sliding block through `ServerConfig::platforms`
  and the spinning stick and bats through its simulation hook.
- Each client copies every snapshot into its Scene (`applySnapshot`); a player
  missing from the snapshot is removed, so disconnects clean up.
- Each frame, the engine's `FrameScheduler` runs two tasks in parallel: the local survivor on the
  main thread and the network fetch on a worker.

Files: `VampireWorld` (rules, shared by client, server, offline and tests),
`VampireEntities.hpp` (sprites), `VampireSurvivors.cpp` (client),
`VampireServer.cpp` (server). Tests: `tests/VampireWorldTests.cpp` (24 checks).

Sprites: survivors use the Nyx idle sheet and bats the Bigfella idle sheet
from the CSC481 sprite selector (see `assets/README.md`).
