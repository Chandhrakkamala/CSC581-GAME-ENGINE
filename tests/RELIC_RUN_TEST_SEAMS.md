# Relic Run test seams

`games/raghav_game/RelicRun` owns SDL input reads, entity movement, collision
responses, and rendering. The game-local `RelicRunState` type isolates the
relic and exit progression rules so they can be tested without opening a
window.

## Implemented state seam

`RelicRunState` exposes the window-free progression operations needed by the
game. The optional-jewel refinement adds score collection without changing the
required relic-and-exit objective:

```cpp
void reset();
void collectJewel();
void collectRelic();
void tryExit();
int jewelsCollected() const;
bool hasRelic() const;
bool completed() const;
```

`RelicRunIntentTests.cpp` verifies the intended progression contract:

1. A new run begins with no jewels, no relic, and no completion.
2. Each collected jewel increments the jewel count, including many collection
   operations in one run.
3. Jewels are optional: regardless of their count, they neither grant the
   relic nor unlock or complete the exit.
4. Collecting the relic still does not immediately win.
5. The exit remains locked without the relic and completes the run after the
   relic is collected.
6. Reset clears jewels, relic ownership, and completion.

The tests deliberately do not prescribe how jewels are stored, rendered,
positioned, or detected. Those are game implementation details.

## Remaining gameplay seams

Movement and collision behavior still depends on live `Entity` objects and
the SDL-backed game callback. If later milestones require more game-level unit
coverage, extract a window-free level model that accepts a `PlayerIntent` and
owns player, platform, hazard, and patrol state. That model would support tests
for:

1. Grounded-only jumping and no repeated jump while airborne.
2. Landing from above without treating side or underside contact as landing.
3. Patrol reversal and endpoint clamping.
4. Deterministic reset after fire, enemy, and falling collisions.
5. Relic restoration and exit relocking after reset.
6. Stopping ordinary simulation after completion.
7. Jewel placement, collision collection, visual removal, and score rendering.

These future tests should describe intended behavior rather than reproduce
accidental implementation details.
