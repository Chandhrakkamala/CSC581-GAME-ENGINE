# Vampire Survivors (Milestones 3 and 4) - Chandhra's individual game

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


## Milestone 4: events, networked events, kill-cam

Gameplay now runs on the shared engine's event system (`VampireGame.hpp`,
`VampireRules.hpp`). Nothing in this game uses SDL events for gameplay logic.

| Part 2 item | How it is done | Code |
|---|---|---|
| Four event types that create gameplay | **Input** (keys become `InputEvent`s) -> **Collision** (the authority sees a survivor in a pit/grave, under the stick, or touching a bat) -> **Death** (cause: pit, grave, stick, bat) -> **Spawn** (the survivor respawns where the rules say; the night director summons bats). Each handler changes the game, e.g. Death flashes the screen and counts a death, Spawn teleports the survivor or adds a bat to the world. | `GameRules`, `VampireGame` |
| Networked interaction that relies on the event system | Clients send only **Input** events; the **server** is the rules authority: it judges Collision/Death/Spawn and the engine's `NetworkEventBridge` broadcasts Death and Spawn to every client. A client cannot announce a death (Death/Spawn are ToClients routes; the server rejects anything else). | `VampireAuthority`, `VampireServer.cpp` |
| Unique application | **Night director**: a server-run rule that deals with standing still. The level's own bats leave a player who is still alone. After ~3 s of standing still (known only from the Input events the client sent) the director raises a Spawn event: a **guide** (a black shadow of the player themselves, the survivor sprite) appears next to that player, shows a "MOVE!" speech bubble and plays a chime on that player's machine. When the player moves, the director raises a Death event for the guide, it vanishes, and the level's bats chase the moving player again. The game becomes about *keeping moving*. | `GameRules::direct`, `GameRules::release`, `VampireAudio.hpp` |
| Replay by in-game trigger | **Kill-cam**: the replay recorder always runs on a rolling window (about 10 s at 60 fps). When your Death and Spawn arrive, the game starts playback automatically: the same handlers run again with the recorded events, the screen is tinted with cinema bars, and when it ends you are back in the live game at your spawn. There are no replay keys. While watching, the client reports itself `paused`, so the server cannot kill you again. | `VampireGame::onSpawn`, `ReplayController` |

Offline (`--offline`) the same `GameRules` run inside the client, so the single
player game uses the identical event path, and the kill-cam replay is checked
for exactness (the replay must regenerate the same Collision/Death/Spawn
events in the same frames).

Tests: `vampire_event_tests` (rules, director, offline kill-cam, in-memory and
real-socket client/server flows, forged Death rejected).

Robustness (shared engine review): events are announcements and the snapshot is the record. The rules publish a baseline (per-player death count and respawn point) in every snapshot, so a client that misses a Death/Spawn, joins late or reconnects catches up. The server validates every client input (actor bound to the connection, known action, sane range, not while watching a kill-cam). See docs/MILESTONE4_ENGINE_DESIGN.md section 6.
