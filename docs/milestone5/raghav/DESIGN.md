# Milestone 5 (Raghav): Bubble Burst and Snake prototype

Branch: `feature/m5-bubble-shooter-and-snake`, cut from `MILESTONE-5/GAME-ENGINE`
(Chandra's engine work; rebased onto her pool-only engine, commit `a027a40`).
No engine files change on this branch.

## Problem and constraints

- Handout Section 3 game: a bubble shooter. Minimums: at least 2 colors, at
  least 2 rows at start, bubbles lower periodically, a gun that rotates and
  fires from keyboard or mouse, game over when bubbles reach the bottom.
- Handout Section 1: new games must use the custom allocator (pool for some
  object type, sized by the designer).
- Handout Section 2: a chord or sequence made of keys that already do
  something alone, producing a distinct behavior.
- The team chose Space Invaders and Brick Breaker for Chandra, so this branch
  builds Bubble Burst (Section 3) and a Snake prototype (Section 4).
- The writeup must diff game code against Relic Run, so game code reuses the
  engine's core events and allocators instead of re-implementing them.

## Caller sketch (written before the types)

```cpp
bubble::BoardConfig config;                       // 10 columns, radius 24, ...
bubble::Board board(config, bubble::levelOne());  // layout as text rows
board.events().raise(InputEvent{1, "aim", -1});   // held left
board.events().raise(InputEvent{1, "fire"});      // what the Space key produces
board.step(1.0f / 60);                            // move shot, snap, pop, drop
if (board.status() == bubble::Status::Lost) ...
board.memory();                                   // pool stats for the HUD
```

The SDL client only turns keys into InputEvents (through Chandra's
`InputPatternSystem`) and draws `board`. Tests drive the same public path.

## Core types and ownership

| State | Owner | Representation | Why |
|---|---|---|---|
| Bubbles stuck in the grid | `Board` | Fixed `std::vector<Cell>` sized rows x cols at construction | The grid never grows; a flat array needs no allocator at all |
| Shot in flight | `Board` | `std::optional<Shot>` | At most one at a time |
| Popping and falling bubbles | `Board` | engine `PoolAllocator<FallingBubble>`, fixed, capacity = grid cells | Created and destroyed in bursts on every match: the churn a pool is for |
| Sparks | `Board` | engine `PoolAllocator<Spark>`, fixed, 192 slots (`BoardConfig::sparkCapacity`); `create()` returns null when full | Pure decoration: a full pool skips the effect, never fails the game |
| Flood-fill work lists | `Board` | `arcade::StackAllocator` scratch (game side; the engine is pool-only), rolled back after each shot | Built and thrown away inside one event handler |
| Score, bomb charge, aim, current/next bubble, ceiling drop | `Board` | plain members | One owner, one thread |

Grid geometry: offset hex rows. Odd rows shift right by one radius and hold one
cell fewer. Lowering moves the whole grid down by one row height in pixels, so
row parity, and therefore every neighbor rule, never changes.

## Event flow (engine core events, Milestone 4 manager)

| Event | Raised when | Handler does |
|---|---|---|
| `InputEvent` "aim" / "fire" / "swap" / "bomb" | client (or test) | change aim, launch shot, swap, launch bomb |
| `CollisionEvent{shot, target}` | shot touches a bubble or the ceiling | snap into the grid, find the match or blast, find floating bubbles |
| `DeathEvent{bubble, shot, cause}` | per popped or dropped bubble | clear the cell, start a pool animation, add sparks and score |
| `SpawnEvent{id, "next"}` | after each launch | load the next bubble into the gun |
| `CeilingLowered` (game event) | every `lowerEverySeconds` of game time | move the grid down one row; check game over |

## Special bubbles (the twist)

- **Bomb**: fired by the Left+Right chord when the bomb meter is full (3 matches).
  Clears every bubble whose center is within 4.3 radii (just over two bubble widths), stones included.
- **Rainbow**: sometimes loaded as the next bubble. Takes the color of the
  bubble it hits, then matches normally.
- **Stone**: part of the level. Never matches; only falls when cut loose or bombed.

## Options considered

| Choice | Option | Verdict |
|---|---|---|
| Where to pool | Grid cells | Rejected: the grid is fixed; pooling it adds indirection for no allocation saved |
| | Transient bubbles and sparks | **Chosen**: these are allocated and freed every match |
| Grid storage | `Scene` components per bubble | Rejected: flood fill needs neighbor lookup by (row, col), which a map by ObjectId cannot give cheaply |
| | Flat array of cells | **Chosen** |
| Chord policy | `Defer` | Rejected: Left/Right have no tap action to cancel, and aim must not lag |
| | `Overlay` | **Chosen**, mainly for clarity: Left/Right have no tap bound (aim reads held keys), so `Defer` would have nothing to delay. Holding both keys also cancels rotation (left + right = 0) |

## Verification

| Requirement | Check |
|---|---|
| >= 2 colors, >= 2 rows at start | `bubble_burst_tests`: level layout test |
| Lowering periodically | test: after `lowerEverySeconds`, every bubble is one row lower |
| Rotate and fire | test: aim held for 0.5 s changes the angle; fire launches; shot snaps |
| Game over at bottom | test: lowering into the deadline sets `Status::Lost` |
| Match of 3 pops, floating bubbles drop | tests on crafted layouts |
| Pool use | test: a pop fills the FallingBubble pool, animations return it |
| Chord | test: Left+Right through `InputPatternSystem` produces "bomb"; bomb clears stones |
| Playable | manual run plus screenshots captured with `--frames N --capture file.bmp` |
