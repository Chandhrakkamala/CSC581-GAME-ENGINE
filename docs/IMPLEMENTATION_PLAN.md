# Cyberpunk Escape Milestone 1 Implementation Plan

Status: implementation, build, smoke, cleanup, and engine tests verified; user playtesting remains

Last updated: 2026-09-09

This is the execution plan for Raghav's CSC 581 individual game. It complements [DESIGN.md](DESIGN.md), which remains the long-lived record of architecture and game-design decisions. Checkboxes in this file are evidence gates. A box must not be checked until the behavior exists and has been verified.

## 1. Intended outcome

Build a short, finite 2D platformer called **Cyberpunk Escape** using the shared SDL3 engine.

The player controls a cyborg from the left side of a 1920x1080 logical level. The player can walk, climb a sequence of platforms, avoid a horizontally patrolling drone, and reach an exit beacon on the right. Reaching the beacon visibly completes the level. The game uses normal downward gravity. Gliding, shooting, random enemies, scrolling, and sprite animation are deferred.

The Milestone 1 priority is a small game that clearly demonstrates all six CSC 581 tasks. Rectangle-based visuals are acceptable for the first complete implementation.

## 2. Scope boundaries

### Shared engine responsibilities

Code under `engine/` may know about reusable concepts only:

- SDL initialization and shutdown.
- Window, renderer, event loop, and timing.
- Generic entities with transforms, velocity, shape/color, update, bounds, and rendering.
- Configurable gravity that can be applied selectively.
- Keyboard-state polling and held/newly-pressed queries.
- Generic collision facts, such as AABB overlap.
- Conversion from logical coordinates to pixel or proportional screen coordinates.

The engine must not know the meanings of cyborg, drone, platform, exit, win, reset, patrol route, or jump permission.

### Cyberpunk Escape responsibilities

Code under `games/raghav_game/` owns:

- Level coordinates and entity colors or assets.
- Which entities receive gravity.
- Player speed, jump impulse, and grounded state.
- Drone patrol endpoints and direction changes.
- Platform collision response.
- Player reset rules.
- Win detection and completed-state presentation.
- Control bindings.

### Proposed game file structure

```text
games/raghav_game/
  main.cpp                 Minimal program entry point and callback wiring
  CyberpunkEscape.hpp      Game-owned state and public update/render API
  CyberpunkEscape.cpp      Controls, simulation, collisions, reset, and win rules
  assets/                  Deferred course-provided assets and attribution record
```

`main.cpp` should stay small. It creates `engine::Engine` and `CyberpunkEscape`, initializes the engine, and passes the game's update and render functions to the shared loop.

## 3. Existing scaffold and expected changes

The current repository already has a usable architectural base:

- `engine::Engine` owns SDL, the window, renderer, input update, timing, and frame presentation.
- `engine::Entity` provides logical coordinates, velocity, bounds, update, and rectangle rendering.
- `engine::Physics` provides configurable gravity and selective application through `affectedByGravity`.
- `engine::Input` provides held and newly pressed keyboard-state queries.
- `engine::Collision::overlaps` provides generic AABB detection.
- `engine::Scaling` converts both position and size in proportional mode.

`games/raghav_game/main.cpp` is now a small callback bridge. `CyberpunkEscape` owns the rectangle-based player, platforms, drone, exit, reset, and completion rules.

The first implementation should preserve the engine/game boundary. Shared APIs should change only when a generic behavior is genuinely missing or untestable.

### Integrated implementation and verification snapshot

The current implementation uses gravity `980`, jump velocity `-650`, player speed `320`, drone speed `150`, a full-width ground, and staircase-style raised platforms. The route is intended to be finite and traversable under those values, but the full route still requires user playtesting. The shared engine intent tests are integrated through CTest; game rules still read SDL input directly, so the window-free game-logic seam remains future work.

Verified integration evidence:

- Full CMake configure and build pass.
- `raghav_game` and `chandhra_game` both link and remain running during smoke tests.
- The engine intent suite passes 13/13 when run directly.
- CTest and the direct test executable both pass 13/13 after cleanup.
- Cleanup scales the victory text and propagates `Engine::run` failure from `main.cpp`.

Implemented but still requiring interactive user verification:

- Completing the full staircase route.
- Grounded jump and no-double-jump behavior.
- Platform collision feel, including side and underside contacts.
- Drone collision reset.
- Exit completion and restart.
- Pixel and proportional scaling after window resizing.

## 4. Logical coordinate system and level specification

All game simulation uses a fixed 1920x1080 logical coordinate system. Positive X points right and positive Y points down. Scaling affects rendering only; it must not alter gameplay coordinates or collision results.

### Tunable movement values

Initial values for implementation and playtesting:

- Horizontal player speed: `320 logical pixels/second`
- Gravity: `980 logical pixels/second squared`
- Jump velocity: `-650 logical pixels/second`
- Drone speed: `150 logical pixels/second`
- Player spawn: `(120, 916)`

These values are design defaults, not rubric requirements. The lead agent may tune them after playtesting, but changes must be recorded in the decision log.

### Entity and surface coordinates

The following rectangle list is the initial authored level. All values are `(x, y, width, height)` in logical pixels.

- Player: `(120, 916, 48, 64)`
- Ground: `(0, 980, 1920, 100)`
- Raised platforms: `(320, 840, 280, 40)`, `(720, 700, 300, 40)`, `(1100, 560, 300, 40)`, and `(1500, 700, 360, 40)`
- Drone: starts at `(760, 636, 56, 64)`; its left edge patrols from `760` to `864`, leaving its right edge at or before `920`
- Exit beacon: `(1760, 620, 48, 80)`

The full-width ground makes the room forgiving, while the staircase of raised platforms makes jumping necessary to reach the exit. Each height difference is 140 logical pixels, within the implemented jump height.

Before finalizing the coordinates, manually verify all of the following:

- The first raised platform can be reached from the ground.
- Every raised platform can be reached without landing inside geometry.
- The drone can be avoided with a normal jump or by waiting for its patrol.
- The exit can be reached without relying on frame-rate-specific behavior.

If a jump is unfair, tune the level layout before increasing the jump impulse. The level should communicate the intended path through geometry alone.

## 5. Game state model

### Top-level state

The current implementation uses a game-owned `completed_` flag. While false, it permits player movement, physics, patrol movement, collision resolution, reset, and win detection. While true, it freezes gameplay motion and displays a scaled completion panel and text. `R` returns the game to normal play.

### Player state

The game owns:

- `grounded`: whether the player was supported at the end of the latest simulation step.
- Spawn position.
- Current position and velocity through the generic entity.

At the start of each player update, set `grounded` to false. Set it to true only after resolving a valid downward landing. A jump is accepted only when `grounded` is true and the jump key becomes newly pressed.

### Reset behavior

`resetLevel()` must:

- Restore `GameState::Playing`.
- Restore player position to spawn.
- Clear both velocity components.
- Restore the player's grounded status consistently with spawn placement.
- Restore the drone to its initial position and patrol direction for deterministic retries.
- Leave the configured gravity and scaling mode unchanged.

The game calls `resetLevel()` when:

- The player overlaps the drone.
- The player falls below the logical level boundary, for example when `player.y > 1080`.
- The user newly presses `R`.

## 6. Frame and update ordering

The order is part of the design because changing it can introduce one-frame input lag, unreliable jumping, or incorrect collision response.

### Engine frame order

The shared engine currently performs:

1. Poll SDL events. Only window close uses event-driven gameplay control.
2. Update the keyboard-state snapshots with `SDL_GetKeyboardState`.
3. Calculate and clamp frame delta time.
4. Call the game's update callback.
5. Read the actual window dimensions.
6. Clear to blue.
7. Call the game's render callback.
8. Present the frame.

### Game update order

For each frame:

1. Process one-shot commands that should occur once per rendered frame: `P`, `R`, and Escape.
2. If the game is `Won`, accept reset/quit controls, skip movement simulation, and return.
3. Read held horizontal movement input and set the intended player X velocity.
4. Read the newly pressed jump input. If grounded, set player Y velocity to the jump impulse and clear grounded.
5. Save the player's previous bounds, apply gravity to the player only, update its position, clamp horizontal bounds, and resolve top-down platform landings.
6. Update the drone patrol.
7. Test player-drone collision and reset immediately if detected.
8. Test player-exit collision and enter the completed state if detected.
9. Render from the final post-collision state.

The engine caps each frame delta at `0.1` seconds. The current implementation does not use simulation substeps or a terminal fall-speed clamp.

## 7. Collision detection and response algorithm

### Detection boundary

The shared engine reports generic overlap through `engine::Collision::overlaps(const Entity&, const Entity&)`. It does not decide what an overlap means.

The game interprets collision pairs:

- Player and platform: resolve a valid downward landing.
- Player and drone: reset.
- Player and exit: win.

### Platform landing

For each static surface in each frame:

1. Record the player's previous bottom before integration.
2. Integrate player movement.
3. Compute the current player and platform bounds.
4. Confirm horizontal overlap using strict AABB interval overlap.
5. Confirm the player is moving downward or stationary vertically: `velocityY >= 0`.
6. Confirm the player approached from above: `previousBottom <= platformTop + epsilon`.
7. Confirm the player reached or crossed the platform top: `currentBottom >= platformTop`.
8. Snap `player.y` to `platformTop - player.height`.
9. Set `player.velocityY` to zero.
10. Set `grounded` to true.

Use a small epsilon, initially `1 logical pixel`, only to stabilize contact. Do not resolve a side hit or an underside hit as a landing.

This crossing test prevents side and underside contacts from being misclassified as a landing. The `0.1` second delta cap limits extreme frame movement, but does not guarantee tunneling prevention in every future level configuration.

### Horizontal level boundaries

Clamp the player to `x >= 0` and `x + width <= 1920`. The current full-width ground has no player-reachable fall gap.

### Drone collision

After platform resolution, call the shared generic overlap function for player and drone. On overlap, call `resetLevel()` once and end the remaining simulation work for that rendered frame.

### Exit collision

After hazard collision, call the shared generic overlap function for player and exit. On overlap, set `GameState::Won`, clear player velocity, and end remaining simulation work for that frame.

Hazard detection precedes exit detection so a simultaneous drone/exit overlap cannot award a win.

### Drone patrol

The drone is not affected by gravity. It moves continuously along a predefined horizontal segment.

For each frame:

- Add `direction * droneSpeed * dt` to drone X.
- If X passes an endpoint, clamp to that endpoint and reverse direction.

Clamping before reversal prevents endpoint overshoot from accumulating and keeps the route deterministic.

## 8. Controls

- `A` or Left Arrow: held movement left.
- `D` or Right Arrow: held movement right.
- Space or `W`: newly pressed jump while grounded.
- `P`: newly pressed scaling-mode toggle.
- `R`: newly pressed deterministic level reset.
- Escape: quit through the engine stop mechanism if exposed to the game, or through an agreed shared quit API.
- Window close: quit through the existing SDL event path.

If both left and right are held, horizontal velocity is zero. This makes contradictory input deterministic.

## 9. CSC 581 acceptance criteria

The assignment separates reusable engine work, individual game demonstration, and the individual writeup. This plan covers implementation and evidence for the first two. Raghav must write the reflection in his own words.

### Task 1: Core graphics and running the engine

Engine acceptance:

- [x] SDL3 initializes successfully in smoke tests.
- [x] The shared engine creates a 1920x1080 resizable window and renderer.
- [x] The shared loop clears, updates, renders, and presents; window-close behavior remains part of the manual checklist.
- [ ] Shutdown releases renderer, window, and SDL resources cleanly. Implemented, but manual close verification remains.

Game acceptance:

- [x] `games/raghav_game/main.cpp` calls shared engine initialization and loop functions and propagates loop failure.
- [x] The game launches and renders through the shared engine in smoke testing.
- [ ] The game is playable from spawn to a visible ending. Implemented, but the complete route remains a user playtest.

Evidence to record:

- Engine and game file locations.
- Clean build command and successful launch.
- Screenshot or short capture of the running level if the submission permits it.

### Task 2: Generic entity system and three specific entities

Engine acceptance:

- [x] A generic entity can store position and renderable shape data.
- [x] A generic entity can update position from velocity and delta time.
- [x] The engine entity code contains no Cyberpunk Escape concepts.

Game acceptance:

- [x] Static ground and raised platforms are implemented and rendered.
- [ ] The cyborg is controllable. Implemented, but interactive movement remains part of route playtesting.
- [ ] The drone moves continuously on a predefined patrol without player input. Implemented, but interactive observation remains.
- [x] Static surfaces, player, and drone use visually distinct rectangle treatments.

### Task 3: Physics

Engine acceptance:

- [x] Gravity strength is changed through a public function and is covered by passing intent tests.
- [x] Gravity can be applied selectively to entities and is covered by passing intent tests.

Game acceptance:

- [ ] The player accelerates downward and follows a visible jump arc. Implemented, but interactive verification remains.
- [ ] Static platforms and the drone do not fall. Implemented, but interactive observation remains.
- [ ] Landing cancels downward velocity and permits another jump. Implemented, but collision feel remains a user playtest.
- [x] The game sets gravity through the shared physics API.

### Task 4: Input handling

Engine acceptance:

- [x] Gameplay keyboard input is read from `SDL_GetKeyboardState`.
- [x] Event handling is limited to lifecycle events such as window close.
- [x] The game can query held and newly pressed states through an abstract interface.

Game acceptance:

- [ ] Holding left or right moves the player continuously. Implemented, but interactive verification remains.
- [ ] Jump occurs only on a new press while grounded. Implemented, but no-double-jump playtesting remains.
- [ ] Holding `P`, `R`, or jump does not retrigger the action every frame. Implemented through edge-triggered input, but manual verification remains.

### Task 5: Collision detection and response

Engine acceptance:

- [x] A generic function takes two entities and returns true or false for AABB overlap; collision intent tests pass.
- [x] Detection code has no game-specific response behavior.

Game acceptance:

- [ ] The player lands on ground and raised platforms without visible sinking. Implemented, but collision feel remains a user playtest.
- [ ] Side and underside contacts are not misclassified as landings. Direction-aware logic is implemented, but manual verification remains.
- [ ] The player does not tunnel through a surface in normal operation or during the intentional slow-frame test. Manual verification remains.
- [ ] Player-drone overlap resets the level deterministically. Implemented, but manual verification remains.
- [ ] Player-exit overlap visibly completes the level. Implemented, but win/restart playtesting remains.

### Task 6: Scaling, required for CSC 581

Engine acceptance:

- [x] Rendering supports pixel-based constant size and proportional scaling; engine intent tests pass.
- [x] Proportional mode scales position and dimensions from the 1920x1080 logical reference; engine intent tests pass.
- [x] Scaling mode can be changed through a public engine interface; toggle tests pass.

Game acceptance:

- [ ] A newly pressed `P` toggles the mode through the input system. Implemented, but manual key verification remains.
- [ ] Resizing the window makes the two modes visibly different. User playtesting remains.
- [ ] Collision and movement behavior remain in logical coordinates and do not change between modes. User playtesting remains.
- [ ] Objects, including victory text, remain spatially coherent in proportional mode. Cleanup implemented the text scaling; resized-window verification remains.

## 10. Automated test plan

Current evidence: CTest and the engine intent executable both pass 13/13 tests after cleanup. Window-free game-logic tests remain deferred behind the documented test seam.

Tests must be written from this intended behavior and the rubric before the test agent studies implementation details. Avoid tests that merely preserve accidental behavior.

Prefer CTest with small C++ test executables and no new third-party test dependency unless the lead agent approves one.

### Shared engine tests

- AABB overlap returns true for partial overlap, containment, and identical rectangles.
- AABB overlap returns false for separated rectangles and edge-only contact if strict overlap remains the documented rule.
- Configured gravity changes vertical velocity by `gravity * dt`.
- Gravity step affects opted-in entities and leaves other entities unchanged.
- Pixel mode returns the original logical rectangle.
- Proportional mode scales X, Y, width, and height independently by window/reference dimensions.
- Scaling mode toggles from Pixel to Proportional and back.
- Entity update integrates both velocity components by delta time.

### Game-logic tests

Where necessary, isolate pure game rules from rendering so they can be tested without opening a window.

- Reset restores player and drone positions, velocities, direction, state, and grounded condition.
- Left and right held together result in no horizontal movement command.
- Jump is rejected while airborne.
- A downward crossing from above lands exactly on the platform and sets grounded.
- A side overlap does not snap the player to platform top.
- An upward underside contact does not snap the player to platform top.
- Drone endpoint overshoot is clamped and reverses direction.
- Drone overlap causes reset, not win.
- Exit overlap changes `Playing` to `Won` and freezes movement.
- Falling below the level resets the game.

Input hardware polling and actual window resizing should also be manually tested because they depend on SDL runtime state.

## 11. Manual test matrix

Each case must be run in a clean build before declaring Milestone 1 complete.

### Build and lifecycle

- **M01 Clean configure/build [VERIFIED]:** Full CMake configure/build passed and both game executables linked.
- **M02 Launch Raghav game [SMOKE VERIFIED, INTERACTION PENDING]:** `raghav_game.exe` remained running. Visual route testing remains.
- **M03 Close window:** Use the window close button. Expected: process exits cleanly without a crash.
- **M04 Teammate regression [SMOKE VERIFIED]:** `chandhra_game.exe` linked and remained running.

### Entities and motion

- **M05 Static surfaces:** Observe ground and raised platforms for ten seconds. Expected: no movement.
- **M06 Player movement:** Hold each left/right binding. Expected: smooth controlled movement in the correct direction.
- **M07 Contradictory movement:** Hold left and right together. Expected: player does not drift.
- **M08 Drone patrol:** Do not provide input for ten seconds. Expected: drone continuously follows its predefined route and reverses at both endpoints.

### Physics and jumping

- **M09 Falling:** Walk off a platform. Expected: downward acceleration is visible.
- **M10 Jump:** Press jump once while grounded. Expected: one jump arc followed by a landing.
- **M11 Held jump:** Hold jump. Expected: no repeated automatic jumping unless that behavior is later explicitly designed.
- **M12 Air jump:** Press jump again in midair. Expected: no second jump.
- **M13 Selective gravity:** Observe drone and platforms while player falls. Expected: only player responds to gravity.

### Collision response

- **M14 Ground landing:** Fall onto ground. Expected: player rests flush on top without sinking or jitter.
- **M15 Raised-platform landing:** Land on each elevated platform. Expected: same stable response.
- **M16 Underside contact:** Jump into a platform from below. Expected: player is not teleported onto it.
- **M17 Side contact:** Move into the side of a raised platform. Expected: contact is not treated as a landing.
- **M18 Slow-frame resilience:** Move or pause the window in a way that produces a large frame delta, then land. Expected: the engine's `0.1` second delta-time cap avoids an extreme simulation step. This is a manual observation, not proof against all tunneling cases.
- **M19 Drone contact:** Touch the drone. Expected: player and drone reset to deterministic starting state.
- **M20 Defensive fall reset:** The current full-width ground does not expose a player-reachable fall gap. Treat the below-level reset as defensive behavior and verify it only after a future level change creates a reachable gap.

### Completion and reset

- **M21 Reach exit:** Reach the beacon. Expected: a visually unmistakable `Won` state and frozen gameplay.
- **M22 Reset during play:** Press `R`. Expected: deterministic reset once.
- **M23 Reset after win:** Press `R` in the completed state. Expected: normal play restarts.

### Scaling

- **M24 Pixel mode resize:** Select Pixel mode and resize the window. Expected: logical rectangle pixel sizes remain constant; clipping at smaller windows is acceptable if documented as pixel-mode behavior.
- **M25 Proportional mode resize:** Select Proportional mode and resize the window. Expected: position and size change in proportion to the window dimensions.
- **M26 Toggle debounce:** Hold `P`. Expected: only one mode change until released and pressed again.
- **M27 Gameplay invariance:** Complete the same jump and collision sequence in both modes. Expected: simulation and collision outcomes are unchanged.

## 12. Agent orchestration and execution sequence

The user-requested orchestration model is mandatory for implementation. Documentation work is independent from code implementation.

### Roles

- **Lead Sol orchestrator:** Owns the implementation plan, dependency graph, architecture decisions, difficult code changes, integration, conflict resolution, build verification, manual rubric verification, and final report.
- **Independent Sol design-document maintainer:** Works only in `docs/`. While other agents run, compares their reported intent and verified results against `DESIGN.md` and this plan. Records decisions, changes planned status to verified status only after evidence exists, and prevents documentation drift. This role does not implement game code.
- **Terra implementation agents:** Handle narrowly scoped, lower-risk tasks selected by the lead Sol agent. Their write scopes must not overlap.
- **Independent Terra test agent:** Reads this plan and rubric intent before reviewing implementation. Adds tests for intended behavior, including negative and edge cases. It must not redefine correctness to match existing code.
- **Terra cleanup agent:** Runs after functionality and tests pass. Removes duplication, improves names and organization, checks engine/game boundaries, and avoids behavioral redesign.

### Phase 0: Baseline and branch safety

Lead Sol:

1. Confirm the active branch and clean/dirty worktree without discarding user changes.
2. Pull or fetch only when authorized and necessary.
3. Build both existing targets from a clean build directory.
4. Record baseline behavior and failures.
5. Start the independent Sol document maintainer with exclusive write access to `docs/`.

Exit gate: both scaffolds build, or baseline failures are documented before implementation begins.

### Phase 1: Test intent and game skeleton

Run in parallel where write scopes do not overlap:

- Terra test agent defines engine and pure game-logic tests from Sections 9 and 10.
- Terra implementation agent creates the `CyberpunkEscape` class/file split and minimal callback wiring under `games/raghav_game/`.
- Sol document maintainer records any approved architecture decision without marking functionality complete.

Lead Sol reviews and integrates. Harder testability decisions, such as extracting collision-response helpers without leaking game semantics into the engine, remain with Sol.

Exit gate: the new game class compiles and tests can be run, even if some intended-behavior tests initially fail.

### Phase 2: Player simulation and static collision

Lead Sol handles the high-risk movement and collision core:

1. Configure gravity through the engine API.
2. Implement horizontal movement, grounded jump gating, terminal velocity, and simulation substeps.
3. Implement direction-aware landing from previous/current bounds.
4. Add level boundaries and fall reset.
5. Tune only enough to make the authored route reliable.

A Terra implementation agent may add static level data and rectangle rendering after interfaces are fixed.

Exit gate: movement, jumping, raised-platform landing, underside/side rejection, and fall reset tests pass.

### Phase 3: Drone, exit, and state transitions

Parallel scoped tasks:

- Terra implementation agent adds deterministic drone patrol behavior and rendering.
- Terra implementation agent adds exit entity, `Won` presentation, and reset controls, if these files do not overlap. If they would overlap, the lead Sol agent performs the integration sequentially.
- Terra test agent adds or adjusts intent tests for patrol endpoints, hazard precedence, reset, and win transitions.

Lead Sol integrates collision ordering and state transitions.

Exit gate: the level is playable from spawn to completion, drone contact resets, and `R` works during play and after winning.

### Phase 4: CSC 581 scaling demonstration

Lead Sol verifies the shared scaling semantics and fixes generic issues if required. A Terra agent may add the game-owned visual indicator and instructions for the `P` toggle.

Exit gate: manual tests M24 through M27 pass, and automated Scaling tests pass.

### Phase 5: Cleanup, documentation, and final verification

1. Terra cleanup agent reviews only after all functional tests pass.
2. Lead Sol reviews cleanup diffs and rejects scope-expanding redesign.
3. Lead Sol runs all automated tests and the complete manual matrix.
4. Lead Sol clean-builds and launches both game targets from PowerShell with the MSYS2 MinGW64 toolchain.
5. Independent Sol document maintainer updates verified statuses, final coordinates/constants, architecture notes, and the decision log from evidence supplied by the lead.
6. Lead Sol performs final diff review and prepares the PR summary.

Current phase status: cleanup, full build, post-cleanup CTest, direct 13/13 engine tests, and both executable smoke tests are complete. Remaining work is the user-run interactive matrix and optional game-logic test seams. The final exit gate is not yet satisfied.

## 13. Risk register and mitigations

### Collision tunneling or false landings

Risk: variable frame time allows the player to cross a thin platform, or a side/underside overlap snaps the player upward.

Mitigation: previous/current bounds, direction checks, the engine delta-time cap, and manual side, underside, and slow-frame tests. Simulation substeps remain a possible future hardening measure rather than implemented behavior.

### Input action repeats

Risk: jump, reset, or scaling toggles every frame while held.

Mitigation: use newly pressed queries for one-shot actions and held queries only for continuous movement. Process one-shot input outside substeps.

### Scaling changes gameplay

Risk: collision coordinates are transformed with window size or only dimensions are scaled, causing visual/collision disagreement.

Mitigation: retain a fixed logical simulation space and convert only render rectangles. Test both position and dimensions.

### Shared engine becomes game-specific

Risk: helper APIs mention player, platform, drone, or win state.

Mitigation: keep collision facts generic and responses in `games/raghav_game/`. Lead Sol and cleanup agent review dependency direction.

### Teammate game regression

Risk: a shared API change breaks `chandhra_game` after the first PR was merged.

Mitigation: build and smoke-test both executables at baseline and after each shared-engine change.

### Level is technically valid but not completable

Risk: jump distances or patrol timing make the exit unreachable or frustrating.

Mitigation: use authored coordinates, deterministic patrol, and a complete manual playthrough after each tuning change.

### Scope expansion

Risk: sprite animation, random enemies, gliding, sound, or scrolling delays required tasks.

Mitigation: do not begin deferred work until all Section 9 acceptance criteria pass with rectangles.

### Agent merge conflicts or inconsistent assumptions

Risk: multiple agents edit the same files or implement different state models.

Mitigation: lead Sol assigns exclusive write scopes, provides this document to every agent, sequences overlapping tasks, and integrates each change before starting dependent work.

## 14. Deferred sprite integration

Sprite integration begins only after the rectangle-based game passes automated tests and manual cases M01 through M27.

Recommended course-selector theme:

- Player: Cyberpunk Cyborg.
- Enemy: Cyberpunk Drone.
- Platforms: Antigrav Engine and/or Antigrav Cart artwork used as visual surfaces only.
- Background: available Cyberpunk backdrop layers.

The user must download the selected course assets and place or attach them with their original filenames and any selector metadata. Before code integration, record:

- Source URL and access date.
- Asset filenames.
- Required attribution or license notice.
- Image dimensions.
- Whether each file is a static image or sprite sheet.
- Frame width, frame height, rows, columns, animation ordering, and intended frame rate.
- Whether transparency is present.

Implementation sequence after that record exists:

1. Add `SDL3_image` only if the selected format requires it.
2. Introduce a reusable texture/resource owner in the engine rather than loading files every frame.
3. Add optional source rectangles to entity rendering or a separate generic sprite component.
4. Keep collision bounds explicit and independent from transparent sprite padding.
5. Replace rectangles one asset at a time: player, drone, platforms, exit, then background.
6. Add animation only after static sprite rendering is correct.
7. Preserve rectangle fallback rendering for debugging if practical.
8. Re-run all automated and manual tests because sprite dimensions must not alter simulation behavior.

Sprite work must not silently change physics constants, level coordinates, or collision boxes. Any necessary adjustment must be recorded as a design decision and retested.

## 15. Deferred features

The following are explicitly outside Milestone 1 implementation unless all required work is complete and the user separately approves expansion:

- Gliding or slow fall.
- Low-gravity or inverted-gravity zones.
- Shooting or combat.
- Random enemy placement.
- Multiple rooms, scrolling camera, or procedural levels.
- Audio and music.
- Particle effects.
- Save data.

## 16. Decision log

- 2026-09-09: Keep the working title `Cyberpunk Escape` until a later naming decision.
- 2026-09-09: Build a finite authored platformer rather than an endless runner or Vampire Survivors-style game.
- 2026-09-09: Use normal downward gravity for Milestone 1.
- 2026-09-09: Use a cyborg player, deterministic drone patrol, and exit beacon.
- 2026-09-09: Finish rectangle gameplay before integrating course-provided sprites.
- 2026-09-09: Keep gameplay and collisions in fixed 1920x1080 logical coordinates; scaling is a rendering concern.
- 2026-09-09: Use a lead Sol orchestrator, an independent Sol document maintainer, scoped Terra implementation agents, an intent-first Terra test agent, and a Terra cleanup agent.
- 2026-09-09: Integrated Cyberpunk Escape and shared-engine refinements pass a full configure/build; both games pass launch smoke tests; engine intent tests pass 13/13 directly.
- 2026-09-09: Cleanup scaled victory text and propagated `Engine::run` failure. Interactive gameplay and resized-scaling verification remain pending.
