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
