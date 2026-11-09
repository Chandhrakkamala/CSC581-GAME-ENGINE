# Milestone 4 engine design: events, networked events, replay

Existing code is marked **(existing)**; everything else is new in this change.
`docs/MILESTONE4_EVENT_MANAGER_TRADEOFFS.md` remains the rationale for the core manager.

```
Games (Relic Run, Vampire Survivors, future games)
   │ subscribe<T>() / raise() / scheduleAt()
EventManager (existing core)  + origin & metadata, erased enqueue, admit filter, observers
   │                    │
NetworkEventBridge   ReplayController        <- both observe dispatch, both use:
   │                    │
EventTypeRegistry (name <-> type <-> key=value serializer, route, role)
   │
ZeroMQ transport (existing) · Scene (existing) · Timeline (existing)
```

## 1. The four design decisions

| Decision | Choice |
|---|---|
| **Representation** | One C++ struct per event type stored in `std::any` (existing). `InputEvent`, `CollisionEvent`, `DeathEvent`, `SpawnEvent` carry IDs, strings and numbers only. Serialization is not in the event: the registry holds it, captured when the type is registered. |
| **Registration** | `subscribe<T>()` by type, returns an ID, `unsubscribe(id)` (existing). New: `addObserver()` sees every event after its handlers ran (used by the bridge and the recorder). |
| **Raising** | `raise()` / `scheduleAt()` only enqueue (existing). New: `enqueueErased(any, due, EventInfo)` for code holding only a `std::any`; an admit filter decides what may enter the queue. |
| **Handling** | `dispatchDue()` orders by due time, then priority, then insertion order, with same-pass follow-ups (existing). Handlers can read `currentInfo()` (origin, source, seq, timestamp). |

Every event carries an **origin**: `Local`, `Remote` (network) or `Replay`. Networking, recording and playback all key off it, which is what stops echoes, re-recording and double-applied effects.

## 2. Event registry

`registry.add<E>(name, route, role, write, read)` stores type-erased serialize/deserialize functions. Payloads are `key=value` tokens with percent-encoded values; one token is one `Message` field, so events travel unchanged through the existing text and binary `WireFormat`.

| Event | Route | Role |
|---|---|---|
| Input | ToServer | Cause |
| Collision | Local | Effect |
| Death | ToClients | Effect |
| Spawn | ToClients | Effect |
| Start/StopRecording, Start/StopPlayback, PlaybackControl | Local | Control |

Route = who may put it on the wire. Role = what it means for replay.

## 3. Networked events (hybrid, server-authoritative)

* `EVENT <source> <seq> <timestampUs> <name> <key=value>...` is a new message on the existing sockets.
* Client -> server on the client's REQ/REP channel, retried until the server answers `OK`. Server -> clients on the PUB socket, on a **second, non-conflated SUB socket** (the WORLD socket is conflated and would drop events), re-published for ~1 s and deduplicated by `(source, seq)`.
* The server accepts only `ToServer` events from clients, and only with `source` equal to the client's own id. A client can never announce a Death or Spawn. Clients accept only `ToClients` events.
* Network threads only write into a mutex-guarded inbox. `NetworkEventBridge::pump()` runs on the simulation thread and is the only code that touches the `EventManager`.
* Received events are raised at local "now" with the sender's timestamp kept as metadata. That is approximate across machines; mapping server time onto the local Timeline is the known precise alternative.

## 4. Replay: input replay with keyframe correction

Handlers are code and cannot be recorded, but they are deterministic functions of (state, event). So the recording stores what the simulation cannot derive: the initial snapshot, each frame's `dt` and world time, **causes** (Role::Cause events and every Remote event), and a keyframe every N frames. **Effects** are recorded only to verify: playback restores the snapshot, re-injects the causes (Origin::Replay), runs the real handlers, and `ReplayReport` compares the regenerated effects with the recorded ones. While playing, the admit filter drops live causes, the playback listener disables the bridge, and keyframes repair drift.

Controlled by events: `StartRecordingEvent`, `StopRecordingEvent`, `StartPlaybackEvent`, `StopPlaybackEvent`, `PlaybackControlEvent{speed, paused}`.

### Game loop contract (the same shape for every game)

```cpp
bridge.pump();                                  // network events -> manager
/* gather input; InputEventSystem raises InputEvents */
replay.beginFrame(liveDt, liveTimeUs);
ReplayController::FrameInput f;
while (replay.nextFrame(f)) {                   // live: once. playing: 0..n times
    simulate(f.dt, f.timeUs);                   // CollisionEventSystem raises Collision
    events.dispatchDue();
}
```

While playback is paused (or in slow motion) no frame advances. `nextFrame()` itself dispatches due events before it returns false, so Resume / Stop / speed controls raised during a paused outer frame are never stuck waiting for a simulated frame. If a Stop takes effect there, `nextFrame()` carries straight on with the live frame.

Rule for deterministic games: simulate only from (state, dt, timeUs, events); no wall-clock reads and no unseeded randomness in the simulation.

## 5. Limits (known, deliberate)

* **Scene snapshots** set the components present in the snapshot; a component *added* later to a surviving object is not removed (Scene has no per-component erase). A destroyed object is recreated with only the engine's seven components (`Scene::recreate`). State outside the Scene needs a game `StateProvider`.
* **Networked-client replay** records Remote events as causes, but does not record the `WORLD` entity snapshots a client receives. Keyframes cover that approximately. Server-side and single-player replay are exact.
* Events queued when playback starts are discarded; control events are kept.
* Recordings live in memory (`Recording` is plain data); saving to disk is not implemented.
* `ReplayController` owns the manager's admit filter.
* Per-priority dispatch bands (slide 44) are not implemented; priority remains a same-time tie-breaker.

## 6. Tests

`event_manager_tests` (existing), `event_system_tests` (manager additions, registry, codec compatibility, bridge rules including forged and spoofed events, two-thread inbox, replay equivalence, keyframe repair, pause and speed, scene snapshots, helpers), `event_network_tests` (real server and two clients, text and binary wire formats, exactly-once delivery despite repeats, forged Death refused).

## 6. Delivery limits, baselines and authority (review findings)

**Replay controls while paused.** The documented loop only dispatched after a simulated frame, so a Resume or Stop raised while playback was paused (or slowed) stayed queued forever. Fixed in `ReplayController::nextFrame()` (section 4). Test: `pausedPlaybackStillObeysControls`, which uses the documented loop unchanged and fails without the fix.

**Event delivery is best effort, so persistent state needs a baseline.** The server repeats each event for about one second and receivers de-duplicate; queues are bounded (`ClientSession` drops the oldest outgoing event when 256 are queued, the bridge inbox rejects at 4096). Drops are no longer silent (`NetworkSession::droppedEvents()`, `NetworkEventBridge::Stats::overflowed`), but de-duplication cannot recover an event that never arrived. The rule for games: **an event announces, the snapshot records.** Anything that must survive loss, late join or reconnection is also part of the periodic world snapshot:
* Vampire Survivors publishes its persistent mechanic state in every snapshot: the bats and guides as shared objects, and a `GameRules::baseline()` record (`kRulesStateId`) holding each player's death count and last respawn point.
* `VampireGame::reconcile()` adopts the baseline when it first sees it (so a late joiner or a reconnecting client does not replay old deaths). If the server has counted a death of this player that no Death event reported for 1.5 s (longer than the server repeats an event), the client respawns where the server put it. The server's re-kill immunity (2 s) is longer than that wait.
* Tests: `lostEventsAreRecoveredFromTheBaseline`, `lateJoinAndRejoinDoNotReplayOldDeaths`.

**Authority: the sender is bound to the payload, and the payload is validated.**
* Engine: `EventTypeRegistry::authorize<E>()` adds a check a server bridge runs on every event a client sends. `registerCoreEvents` binds `InputEvent.playerId` to the authenticated sender, so a client cannot send input for another player (the envelope check alone did not cover the payload). Rejections are counted in `Stats::unauthorized`. Test: `inputPayloadIsBoundToItsSender`.
* Game: `GameRules::onInput` accepts only known actions (`move_x`, `move_y`, `hop`, `pause`), finite values in range (axes within -1..1, flags exactly 0 or 1), and ignores movement from a player who is watching a kill-cam (not in the live world). Deaths, spawns and target choice are never taken from a client: Death and Spawn are ToClients events, and the server derives actor and target from the authenticated source and its own world. Test: `serverValidatesInputPayloads`.
