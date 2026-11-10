# Relic Run Milestone 4 integration

This branch adds event-driven gameplay, a shared pit bridge and historical
state-frame replay to Relic Run. It starts at Chandra's shared-engine and game
commit `ba3a026`. It does not depend on the three pending Vampire Survivors
changes (input phase order, P2P support and survival timing).

## Run and controls

Build with the repository's SDL3/ZeroMQ toolchain. The normal executables are
`raghav_game` (offline), `raghav_server` and `raghav_multiplayer`. For another
computer use `raghav_multiplayer --host SERVER_IP`. Both endpoints accept
`--format text|binary` and must use the same format. The level capability is
`relic-run-m4-v1`, so an M3 client cannot silently join an M4 server.

Existing movement, restart, pause, speed and scaling bindings remain. Walk into
the blue relay on the far bank of the pit to open a green bridge at ground level.
The original crossing must be completed first; the relay then helps the return
journey and teammates, preserving the initial platforming challenge.
The original shuttle/lift route remains usable. The bridge stays open across
personal deaths and restarts, for the lifetime of the server session.

Replay bindings:

- F5 starts a new recording and captures the current frame.
- F6 ends recording.
- F7 plays the recording in a separate historical view.
- F8 pauses/resumes playback, including while game time is paused.
- F9 stops playback and returns to the live world.

The HUD shows recording/playback status, the gate state and counts of the four
gameplay event types. Recording is in memory, capped at 60 real seconds, 7200
frames or an estimated 64 MiB of frame data. Reaching a cap ends recording
with a visible status. A new F5 recording replaces the previous tape. No files
are saved and no cross-build replay compatibility is promised.

## Event ownership and phases

The shared engine still owns the dispatcher and wire bridge. Relic Run owns
`RunInput`, `RunCollision`, `RunDeath`, `RunSpawn`, switch payloads, and their
handlers. Payloads refer to object IDs and a run generation rather than scene
pointers. The world owns its manager and all subscriptions for its lifetime.
The running app injects its game Timeline; headless callers can inject a
ManualClock-backed Timeline. No gameplay handler runs on a socket thread.

`RelicRunWorld::step` queues and dispatches input before movement. At each
physics substep it selects the earliest landing surface, queues its contact,
and lets the collision handler resolve support and velocity. It dispatches
lethal contact before collectibles/exit, then drains Death -> Spawn before
returning from the substep. Spawn is the sole owner of personal reset:
destination, velocity, support, collectibles and progress. Initial placement,
player assignment and manual restart also use Spawn. Stale generations cannot
reset a new life. SDL supplies device state; the custom events own gameplay.

The existing post-scheduler-join merge of remote players/movers remains.
Multiplayer records its state frame after that merge, just before rendering.
Inbound gate events are staged and pumped on the simulation owner; a gate
baseline merged after join is dispatched before the next physics update.

## Shared switch authority

The client queues `SwitchRequest{actor, target}` when it touches the switch.
It retries at a 250 ms real-time interval until the bridge is open. There is
no optimistic local opening in multiplayer. The shared registry binds the
actor to the connection's source ID; the server checks the target and the
player's latest reported position/dimensions against the switch. Player motion
remains client-owned as in M3; this does not claim server-validated movement.

The server emits `GateOpened{revision=1}` once. Clients apply it through their
game handler, changing rendering and landing collision. Repeated requests and
repeated broadcasts do not create additional transitions. Every server world
snapshot also contains the gate revision. Late joiners and clients that miss
the best-effort announcement reconstruct the accepted state through the same
handler. A stale closed baseline cannot undo the open revision. Server restart
starts a new gate session; restart clients as well when restarting the server
(there is no server-session epoch in the current shared protocol). The event
transport's bounded queues and one-second
broadcast retry limits are inherited from the shared engine.

M4 Relic Run explicitly rejects `--p2p`: the current PeerSession does not carry
events. The shared engine's legacy peer demos/tests remain available.

## Replay decision

We use the agreed smaller state-frame design rather than adopting the shared
`ReplayController`'s checkpoint/input re-simulation algorithm. We reuse the
shared EventManager and StartRecording/StopRecording/StartPlayback/
StopPlayback/PlaybackControl event types. A game-owned restore-frame event
delivers each complete historical state into a separate playback world.

A frame captures object transforms, velocity, visuals, previous transforms,
remote membership, collectible flags, progress, spawn/support, owner, run
generation and gate revision. Static level components are rebuilt by the
game adapter; remote membership is explicitly restored. Rendering chooses
the historical world while playback is active. Live local physics waits;
network merges continue into the live world, and outgoing player state always
comes from that live world. No historical transform or gameplay event is
published. Playback uses a microsecond real Timeline independently of game
pause/speed and honors the recorded frame timestamps.

This demonstrates event-controlled historical playback. It does not reproduce
physics from input or serialize pending timers. This distinction is deliberate:
state frames preserve exactly what was shown, including remote arrivals and
movers, without requiring a deterministic simulation or a complete queue
checkpoint. Accepted costs are recording memory and discrete frame playback.

## Verification

The existing full-route and presentation tests remain in place. New tests
assert observable outcomes rather than queue containers or private call counts:

- `relic_run_event_tests`: immediate press/release response; queued pit-to-spawn
  behavior; velocity/progress reset; stale-life rejection; paused restart;
  lethal contact winning over reward; bridge landing; historical movement,
  relic/death/remote membership; paused controls; recording limit; live-world
  and live-event isolation with a positive observer case.
- `relic_run_network_tests`: real server and three clients, in text and binary;
  reject distant, spoofed and invalid requests; no optimistic opening;
  withhold accepted state and observe pit death; deliver the event and observe
  the second player land on the bridge; recover a late join from the baseline
  while dropping announcements; reject stale closed state; prove replay does
  not enter the live sender or overwrite the publishable player position.

Socket tests use per-process randomized port ranges, readiness predicates,
monotonic deadlines and owned RAII teardown. No shared process is killed.
ManualClock controls recording/playback tests. Run `ctest --test-dir build-m4
--output-on-failure` with localhost sockets permitted. Also configure with
`-DENGINE_WITH_NETWORKING=OFF` to verify the offline game does not acquire a
ZeroMQ dependency.

The technical notes support implementation and review. The individual
reflection and screenshot appendix remain separate student deliverables.

Validation on November 9, 2026: the Debug network-enabled build passed all 15
CTest suites, including real TCP tests in both wire formats. The networking-off
build passed all 8 of its suites. The added input suite checks short between-frame
press/release pulses through the real SDL loop, repeat suppression and focus loss.
A real delayed-server test checks event fairness with 40 ms replies and a 16 ms
state interval. A bounded SDL software-renderer run produced
a frame that was visually inspected for the new HUD and switch. Automated
route checks pass. Desktop Computer Use additionally verified short-key jumping,
record/end/play/pause/return controls. A full manual multiplayer route is still
separate from those checks. Game executables now copy MinGW/SDL/ZeroMQ runtime
dependencies after linking. Archives are built by `tools/package_milestone4.py`;
the individual source archive configures with `-DENGINE_BUILD_CHANDHRA_GAME=OFF`.
