# Shared engine changes for Chandra

Base reviewed: `ba3a026` on `milestone-4/chandhra`. Remote main now includes
that work through merge commit `e6870a7` (PR #10). The changes below are local
on `feature/relic-run-milestone-4`; they have not been committed or pushed.

## 1. Preserve short device key presses

Files: `engine/include/engine/Input.hpp`, `engine/src/Input.cpp`,
`engine/src/Engine.cpp`.

- Added `Input::processEvent(const SDL_Event&)` and called it while Engine
  drains SDL's event queue.
- Retain key-down/key-up edges until the next input update. A press and release
  that both happen between keyboard snapshots now produce one just-pressed
  and one just-released observation, while held state remains released.
- Ignore repeated key-down messages as new action edges.
- Release held state on window focus loss and suppress pending press actions
  for that focus-loss update. Reset clears pending and published edges.
- Preserve the existing snapshot backend and public held/edge query methods.
- SDL is still the device adapter; gameplay continues through custom events.

Evidence: `tests/InputDeviceTests.cpp` checks a complete between-frame pulse,
one-update lifetime, repeat suppression, focus loss and SDL_PushEvent through
the real Engine loop. Desktop short F5 and Space presses also worked after
the fix; they did not visibly trigger actions in the earlier desktop check.

## 2. Prevent outgoing events being starved by state traffic

File: `engine/src/net/ClientSession.cpp`.

- Previously, an event could send only when no state/heartbeat was selected.
  If round-trip time exceeded the state interval, state could be due every
  iteration and keep queued events waiting indefinitely.
- Track whether the last request was a state request. After a state request,
  give the oldest pending event a sending opportunity, even if state is due.
- If an event replaces a prepared state request, restore the state's previous
  send schedule and retain its urgent-send flag for the following iteration.
- Keep the existing event FIFO, retry/acknowledgement path, stale-ID pruning,
  queue limits and state-send accounting.

Evidence: `delayedStateTrafficDoesNotStarveEvents` in
`tests/RelicRunNetworkTests.cpp` uses a real server with 40 ms reply delay and
the existing 16 ms state interval. A queued switch request must complete.
This test currently uses the Relic Run network fixture, so it is not a
standalone shared-engine test that can be copied without that fixture.

## 3. Reject overflowing Input player IDs

File: `engine/src/event/CoreEvents.cpp`.

- Check the deserialized player value against UINT32_MAX before converting
  from uint64 to uint32.
- Reject an oversized value rather than allowing it to wrap into a different
  valid actor ID.
- Existing sender/payload authorization remains in place.

Evidence: added an independently specified malformed Input fixture with
`player=4294967297` to `tests/EventSystemTests.cpp`; deserialization must fail.

## 4. Build and runtime packaging

Files: `CMakeLists.txt`, `cmake/CopyRuntime.cmake`, `tests/CMakeLists.txt`.

- Added `ENGINE_BUILD_CHANDHRA_GAME`, default ON. The individual Relic Run
  source archive can turn it OFF without requiring the Vampire source files
  or SDL3_image. Default team builds still include Vampire Survivors.
- Added a Windows/MinGW post-link dependency resolver that copies non-system
  runtime DLLs beside the executable, excludes Windows system libraries,
  reports unresolved dependencies and selects the canonical toolchain copy
  when a DLL is also present locally.
- The helper is currently wired to `raghav_game`, `raghav_multiplayer` and
  `raghav_server`. It is not yet wired to the Chandhra executables.
- Registered the new input-device suite with dummy SDL video and software
  rendering for automated checks.

`CMakeLists.txt` and `tests/CMakeLists.txt` also contain Relic Run-specific
targets/test additions. Those hunks belong to the individual integration;
they should not be mistaken for changes to the EventManager itself.

## Scope and verification

There are no new local edits to EventManager, NetworkEventBridge,
ReplayController, the priority ordering contract, or the event wire format.
The game-owned bridge mechanic and separate state-frame replay are individual
Relic Run changes.

Validation: full project 15/15 suites; networking-disabled 8/8; freshly
extracted individual source archive 13/13. The runtime executables loaded
without the MSYS2 PATH. Desktop checks covered jump and recording/end/play/
pause/return controls. These results do not claim a full human multiplayer
playthrough or guaranteed event delivery.

## Integration order

1. Chandra pushes any remaining fixes to her branch and shares the final SHA.
   Already merged work does not need pushing again.
2. Preserve our local work in scoped commits, excluding older personal notes
   and generated build directories. Separate shared-engine fixes from the
   Relic Run game integration where possible.
3. Fetch the final shared-engine/main state and integrate our commits on top.
   The current main update is only a merge commit with the same tree as our
   base; future fixes may overlap Input, ClientSession or CMake and need review.
4. Rerun both games and the network/offline checks, then open our integration PR.
   Nothing in this changelog authorizes pushing directly to main.
