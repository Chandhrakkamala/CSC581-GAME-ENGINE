# Shared engine review and integration notes

The shared mechanism is reused by both games, but their authority and replay
policies differ. This note records the current contracts for team review.

- `scheduleAt(event, dueTime, priority)` orders by Timeline due time, then
  descending priority at the same due time, then enqueue order. Deterministic
  ordering does not promise deterministic physics or packet arrival.
- The core registry labels Collision as an Effect, Input as a Cause, and
  recording/playback controls as Control. Relic Run's local collision payloads
  are game-owned types and do not need wire-registry entries.
- The bridge transmits Local-origin events on configured routes. Received
  messages are staged; handlers run on the simulation owner. Sender checks,
  payload authorization and game-state validation are separate checks.
- Repeated PUB publication is best effort. Duplicate suppression does not
  recover an event that never arrived. Persistent world state needs a snapshot
  baseline; temporary sounds need not be recoverable.
- Client request scheduling now gives queued events an opportunity after a
  state request. Otherwise, a round trip exceeding the state interval could
  make state continuously due and starve events. A real 40 ms delayed-server
  test verifies the switch event still completes while state is due at 16 ms.
- The input adapter preserves SDL device press/release edges between snapshots.
  The complete press/release pulse is visible for one update even if the final
  held state is released. SDL repeat does not create a fresh action edge.
  Focus loss releases held controls. Gameplay still uses custom game events.
- Core Input deserialization rejects player IDs outside uint32 rather than
  truncating them into a different actor ID.
- Vampire Survivors uses server game rules for death/spawn and an automatic
  kill-cam. Its survivor Spawn handler queues StopRecording/StartPlayback.
  The shared ReplayController re-simulates causes with keyframe corrections.
- Relic Run retains local personal physics/progress and sends SwitchRequest,
  not RunInput. The server accepts the far-bank relay and publishes GateOpened.
  Its state-frame replay restores a separate historical world and does not
  claim deterministic re-simulation. Other players continue during playback.

Windows game targets resolve/copy non-system toolchain runtime DLLs after
linking. `tools/package_milestone4.py` produces separate source archives and a
runtime archive. Source builds remain the reproducible deliverable; the
runtime folder is an additional convenience and must retain its DLLs.
