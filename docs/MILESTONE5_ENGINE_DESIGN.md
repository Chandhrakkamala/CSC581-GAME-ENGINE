# Milestone 5 engine design: memory management and input chords

This covers the engine half of Milestone 5 (Sections 1 and 2). Individual games are not
changed; the spec only requires *new* games to use the custom allocator.

## 1. Memory management

### Requirements and how they map

| Spec | Engine |
|---|---|
| Pool allocator for some type of object | `PoolAllocator<T>`, one pool per object type (class template) |
| Designer specifies the type and the number of objects | `PoolAllocator<Alien> aliens(64)`: type = template argument, number = constructor argument |
| Reserve the memory for those objects | The constructor allocates all 64 slots, aligned, before play starts |
| Wrapper that reserves memory and returns the correct pointers (suggested, optional) | Built, used for the pool-vs-heap measurements, then folded into `PoolAllocator` (see "Pool-only engine" below). `PoolAllocator` itself reserves the memory and returns constructed, aligned `T*`; `make()` returns a `std::unique_ptr` that gives the slot back |

### Design

- **Fixed by default.** A full fixed pool refuses (`nullptr`). Memory use and allocation cost are known
  in advance, which is what a designer wants for most game objects.
- **Optional chunked growth with a maximum** (`PoolOptions::chunked(max, reclaim, growBy)`). The initial
  capacity is still reserved up front (chunk 0); when full, a chunk of `growBy` slots is added, never past
  `max`. Chunks never move, so pointers to live objects stay valid when the pool grows (unlike a
  `std::vector`-style block that reallocates).
- **Optional reclamation.** A grown chunk that becomes empty is released, but one empty chunk is kept as
  a spare (hysteresis), so a count hovering at a chunk boundary does not allocate and free every frame.
  Chunk 0, the designer's reservation, is never released. New objects fill the lowest chunk with room,
  so objects concentrate in early chunks and later ones can empty out.
- **Alignment.** A chunk is `new Slot[count]`, where `Slot` is a union declared `alignas(T)`. Since
  C++17, `new` of an over-aligned type calls the aligned allocation function by itself, so the chunk
  start is aligned for any power-of-two alignment. A type's size is always a multiple of its alignment
  and a chunk holds only slots (no header), so every slot inside it is aligned as well. Creating the
  array constructs no `T` (a slot is raw bytes); objects are built with placement `new` and destroyed
  with an explicit `~T()`. Tested with `alignas(64)` and `alignas(256)` types, in every chunk.
- **Alignment, version history.** The first version reserved chunks with the lecture's manual method
  (`malloc` extra bytes, shift up by `n - (a & (n-1))`, store the shift in the byte before the block).
  A one-byte shift limits alignment to 128 bytes, and because every slot in a pool has the same type,
  the pool only needs its chunk start aligned, which aligned `new[]` provides with no limit, so the
  manual helpers were removed. (Alignment is always a power of two, which C++ requires; that is what
  made the lecture's bitwise formula `a & (n - 1)` valid.)
- **Free lists.** Each chunk threads its free slots through the slots themselves (an index per free slot,
  no extra memory), and the pool keeps the set of chunks with a free slot. Create and destroy are O(1)
  within a chunk.
- **Pointer to chunk.** Chunk address ranges are kept sorted; `destroy(T*)` finds the chunk by binary
  search (one chunk in fixed mode). Size-aligned power-of-two chunks would give O(1) lookup with a bit
  mask, but rounding chunk sizes up to a power of two can waste almost half a chunk, which defeats the
  purpose of chunking. With a handful of chunks the search is effectively constant.
- **Handles.** `PoolHandle{chunk, slot, generation}`. A slot's generation changes when its object is
  destroyed, and a reclaimed chunk restarts above every generation it used, so a stale handle resolves
  to `nullptr` rather than to a newer object in the same memory.
- **Stack allocator: built, then removed.** A lecture-style stack allocator (`alloc / getMarker /
  freeToMarker / clear`) for per-frame scratch memory was implemented and tested, but none of our games
  builds per-frame temporary data that needed it, so it was removed to keep one memory design (the
  pool) instead of maintaining unused code. It can be brought back from version control if a game
  needs throwaway per-frame lists.

### Interaction with the rest of the engine

- **Threading.** Allocators are single-owner, like `EventManager`: a pool belongs to one
  `FrameScheduler` task. Two tasks that create objects get separate pools instead of a shared pool
  behind a lock. Network threads keep exchanging copies through `Guarded`, never pool objects.
- **Events, replay, networking.** Payloads stay IDs or handles, never `T*`: freed slots are reused
  immediately (LIFO), so a stale pointer would silently point at a different live object. Pooled objects
  outside the `Scene` need a game `StateProvider` to be captured for replay. `forEach` visits in a fixed
  chunk/slot order, so replays iterate deterministically.
- **Scene.** Unchanged. Scene IDs are never reused; pool slots are, so a pool slot is never used as an
  `ObjectId`.

### Pool-only engine

The first version had an `ObjectAllocator<T>` wrapper, as the spec suggests, that could hand out objects
from a pool or with `new`/`delete` (a "heap mode", plus a fallback to the heap when a fixed pool was
full). It was used to measure the pool against the heap (below). Once the measurements showed the
pool's advantage, the heap path and the benchmark were removed. That left the wrapper forwarding every
call to the pool, so its one extra feature (`make()`, an owning `std::unique_ptr`) moved into
`PoolAllocator` and the wrapper was removed too. Games now use `PoolAllocator<T>` directly: every game
object comes from the custom allocator, a full pool is handled by the pool's own policy (refuse, or
grow in chunks up to a maximum), and there is one memory design to reason about and test:

```
Game  ->  PoolAllocator<T>  (typed new Slot[] + alignas, free-slot stack, optional chunks, handles)
```

### Measurements taken during development (benchmark since removed)

Release build on Windows/MSYS2; about 950,000 projectile creations, the live count hovering near
3,700 with "boss attack" spikes to about 6,500; mean of 5 trials, capacity 4,096.

| Mode | Create + destroy | Iterate | Heap allocations | Chunks added / freed |
|---|---|---|---|---|
| `new` / `delete` | 75.4 ms | 59.6 ms | 950,000 | – |
| Fixed pool (spilled to heap when full) | 20.4 ms (3.7× faster) | 82.3 ms (1.4× slower) | 96,960 | 1 / 0 |
| Chunked pool | 13.0 ms (5.8× faster) | 67.3 ms (1.1× slower) | 0 | 83 / 78 |

- Creating and destroying objects is where the pool wins: no `malloc`/`free`, just a pop or push on
  the free list. The chunked pool beat the fixed one because the fixed pool, sized for the normal
  load, overflowed to the heap in spikes; the chunked pool grew instead and released the chunks after.
- Iteration was slower than walking a list of heap pointers, because `forEach` checks every slot,
  including empty ones. A dense list of live slots would fix this at a cost of 8 bytes per slot of
  bookkeeping; it was designed but deferred, to be adopted if profiling a game shows the update loop
  over pooled objects matters.
- With an unoptimized (Debug) build, pool iteration looked 2–3× slower than in Release: the pool is
  small template functions that only become a tight loop once the compiler inlines them.

## 2. Input chords and sequences

### Layers

```
engine::Input          device: key state snapshots + ordered, timestamped edges (new: edges())
InputPatternSystem     detection: taps, chords, sequences -> action names
InputEventSystem       events: trigger(action) -> event::InputEvent (new: trigger())
EventManager / game    queue, record, replay, network; game handlers decide behaviour
```

### Design

- The designer gives each pattern its keys (a `std::vector`, so any N), a timing window and an action.
- **Chords** match, in any order, on the press that completes them, when all keys are held and the first
  and last presses are within the window. Keys used by a chord are consumed until released, so one
  physical chord fires once.
- **Overlapping chords: the longer chord wins in every press order.** Trying chords longest first only
  settles the case where one press completes both. With W+D (dash) and W+A+D (super dash), pressing
  W, D, then A completes W+D first. So when a chord completes while a longer chord containing it could
  still complete, the shorter chord *waits*, without using up its keys, until the longer chord's window
  has run out (measured from its first press) or one of the keys is released; if the longer chord
  completes in the meantime, only it fires. This is the lecture's "delay so the chord can preempt"
  idea applied one level up, from single keys to chords. Cost: up to one window of delay for the
  shorter chord, and only when a longer chord containing it is bound. Tested in all six press orders,
  for both policies.
- **Sequences** use a timestamped history buffer and match when the newest presses equal the pattern in
  order, with no gap between steps above `maxGapUs` and optionally the whole pattern inside `maxTotalUs`.
  Any other key pressed in between breaks the sequence. Sequences are tried longest first, so A, D, D
  wins over D, D whatever order they were bound in (both complete on the last D). Known limit: a
  sequence that is the *start* of a longer one (D, D inside D, D, A) fires as soon as it completes, so
  the longer one can never complete; such pairs should not be bound together.
- **Conflict resolution (HID lecture: "delay the event so it can be preempted by the chord").** Each chord
  picks a policy. `Defer` holds the component keys' own taps for the window and cancels them if the chord
  completes (they fire late otherwise, or at release if that is sooner). `Overlay` lets them fire at once
  and adds the chord, for keys that also drive held movement where a delay would feel laggy.
- **Time is game time**, so windows freeze while paused. SDL event timestamps order presses inside one
  frame (two keys pressed within 16 ms) and are converted to game time with the time scale.
- **Output is the existing `event::InputEvent`**, raised through `InputEventSystem::trigger()` (`set()`
  only raises when a value changes, which would swallow repeated one-shot actions). Chords are therefore
  queued, recorded, replayed and sent to the server by the Milestone 4 systems unchanged.

### Changes to existing engine code (all backward compatible)

| File | Change |
|---|---|
| `Input.hpp/.cpp` | Records key edges in arrival order with SDL timestamps (`edges()`, `frameTimestampNs()`); existing queries unchanged |
| `event/CoreEvents.hpp/.cpp` | `InputEventSystem::trigger()`, `playerId()`, `setPlayerId()` |
| `CMakeLists.txt`, `tests/CMakeLists.txt` | New sources and tests |

All 17 test suites (including both existing games' tests and the networking tests) pass; the new tests
also pass under AddressSanitizer and UBSan.

## 3. The second game and the engine

Space Invaders (`games/chandhra_invaders`) needed no engine changes. Everything it uses (loop and
timelines, input, chords and sequences, events, pools, collision, scaling) was already in the engine;
the only shared files it touches are the build files that list the new game and its tests.

It also needed sprite sheets (one row of frames, empty space trimmed, drawn scaled with a tint).
Vampire Survivors already does this in its own folder. Moving that code into the engine was considered
and rejected for now: engine code changes only when a game cannot be built without it, and a small
per-game sprite class was enough. The cost is a duplicated ~100 lines between the two game folders,
which shows up in the code-reuse diff; it is the first candidate to move into the engine if a third
game needs it too.

## 4. The third game and the engine

Brick Breaker (`games/chandhra_breaker`) needed no engine changes. Everything it uses (loop and
timelines, input, chords and sequences, events, pools, collision, scaling) was already in the engine;
the only shared files it touches are the build files that list the new game and its tests.

It is the first game to use `engine::Collision::manifold` for collision *response*: the manifold's normal
says which side of a brick the ball hit, and its depth how far to push the ball back out before
reflecting it. Earlier games only needed to know whether two things touched (`overlaps`). The bricks
are drawn in code in the same style as Vampire Survivors' crypt wall, so the game needs no image files.
