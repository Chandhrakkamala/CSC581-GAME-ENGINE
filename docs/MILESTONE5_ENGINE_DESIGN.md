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
| Wrapper allowing dynamic allocation and the pool, returning the correct pointers | `ObjectAllocator<T>` (`Mode::Pool` / `Mode::Heap`), always returns a constructed, aligned `T*`; `destroy(T*)` works out the source itself |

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
  the pool only needs its chunk start aligned, which aligned `new[]` provides with no limit. The manual
  technique stays in `StackAllocator`, where allocations of different sizes and alignments share one
  block and each start has to be rounded up. Alignment is always a power of two (C++ requires it and
  the allocators check it), which is what makes the bitwise formula valid.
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
- **Stack allocator** (`alloc / getMarker / freeToMarker / clear`) for per-frame and per-level scratch
  memory; never fragments.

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

### Measurements (`allocator_benchmark 20000 4096`, release build)

Workload: about 950,000 projectile creations; the live count hovers near 3,700 and spikes to about
6,500 for 60 of every 500 frames (a "boss attack").

| Mode | Create + destroy | Iterate | Heap allocations | Chunks allocated / reclaimed | Peak memory |
|---|---|---|---|---|---|
| Heap | 80–91 ms | 204–213 ms | 950,000 | – | 154 KB (+ malloc headers) |
| Fixed pool (4,096, spills to heap) | 23–25 ms | 226–238 ms | 96,960 | 1 / 0 | 155 KB |
| Chunked pool (1,024 + 1,024 per chunk) | 19–27 ms | 217–244 ms | 0 | 83 / 78 | 168 KB |

- Both pools are about 4× faster than `new`/`delete` for creation and destruction.
- Iteration costs about the same in all three: the heap objects in this test happen to be allocated
  close together, and the pools scan dead slots too. The pool's advantage is allocation, not traversal.
- The fixed pool spilled about 10% of allocations to the heap during spikes: it was sized for the normal
  load, not the peak. The chunked pool absorbed every spike with no heap fallback, grew about twice per
  spike and released those chunks afterwards, for about 9% more peak memory.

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
| `CMakeLists.txt`, `tests/CMakeLists.txt` | New sources, tests and benchmark |

All 17 test suites (including both existing games' tests and the networking tests) pass; the new tests
also pass under AddressSanitizer and UBSan.
