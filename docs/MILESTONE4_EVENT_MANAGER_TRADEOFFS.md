# Milestone 4 local event manager tradeoffs

This branch adds a local EventManager for team review. The Milestone 4 handout requires queued events, different priorities, and Timeline timestamps. It asks the team to decide how events are represented, registered, raised, and handled. The choices below are a working proposal for those decisions.

Today, [RelicRunWorld::interact](../games/raghav_game/RelicRunWorld.cpp#L176) detects a pit contact and calls the reset directly. The proposed integration would queue a death event and let a handler request a spawn. Relic Run would still own the choice of spawn and the rules for resetting position, velocity, and progress. The engine would own registration, scheduling, and delivery.

## What calling it looks like

Here is a possible game caller. The example types are local to this sketch. The prototype tests exercise the same death-to-spawn flow without changing either game.

```cpp
using engine::event::EventManager;
using engine::event::Priority;

struct Death { int playerId; int spawnId; };
struct Spawn { int playerId; int destinationId; };

EventManager events(gameTimeline);
const auto onDeath = events.subscribe<Death>([&](const Death& death) {
    events.raise(Spawn{death.playerId, death.spawnId}, Priority::High);
});
const auto onSpawn = events.subscribe<Spawn>([&](const Spawn& spawn) {
    resetPlayerAt(spawn.playerId, spawn.destinationId);
});

events.raise(Death{7, 4}, Priority::High);
// Player 7 is still in the old position here.
events.dispatchDue();
// Player 7 has now been reset at spawn 4.

events.unsubscribe(onSpawn);
events.unsubscribe(onDeath);
```

## Representation

- **Prototype. One C++ struct per event type.** A game can add its own type without changing the engine. The engine stores each value behind `std::any`, and a handler receives a typed `const` reference. The queue owns its payload values. Copyable types are required, and a struct containing a pointer still borrows whatever the pointer refers to. Prefer IDs and resolve them when the handler runs. This representation can allocate and needs a separate schema for any type sent over the network.
- **A closed `std::variant` of event structs.** Every possible type appears in one list. Callers can use exhaustive visitors and the queue can store the variants directly. Adding a type to a common variant requires editing that list and rebuilding its consumers. This fits a fixed vocabulary, such as a specific network protocol.
- **Named events with field maps.** A producer might send a string such as `Death` with fields named `playerId` and `spawnId`. This is flexible for scripts and configuration. Misspelled names and incorrect field types need runtime checks. For two C++ games using a shared library, typed structs make those mistakes easier to catch.

## Registration

- **Prototype. Subscribe by type and remove by ID.** Each manager owns its subscriptions. Handlers for one event run in registration order. Subscribers are selected at delivery time. A handler added during a delivery starts with later events. Removing a handler before its turn skips it. A game must unsubscribe before any reference captured by a handler expires.
- **A scoped subscription object.** The object unsubscribes when it goes out of scope. This reduces manual cleanup when scenes or objects own registrations. The design also needs to define what happens if the subscription object outlives the manager. Revisit this when a game has subscriptions that come and go with individual objects.
- **A fixed routing function.** A world could receive every event and switch on the type. The route is easy to follow, especially with one consumer. Adding an independent observer, such as a recorder, requires editing the route or adding a second delivery mechanism.

## Raising and handling

- **Direct calls.** Detecting the pit calls the reset function and waits for it to finish. The control flow is visible and the caller can inspect the result immediately. Each additional response needs an explicit call or a change to the reset function.
- **Immediate observers.** Detecting the pit publishes an event to subscribers. Their callbacks run before the publish call returns. That makes new responses easier to attach. It also lets those callbacks change the world while the producer is still in the middle of its work.
- **Prototype. Queued events with an explicit dispatch point.** Raising stores a value. The simulation calls `dispatchDue()` where it is safe for callbacks to change the world. Raising a follow-up from a handler puts it back in the queue. It can run in the same pass without nesting callback execution. The assignment requires this separation between raising and delivery. The integration still needs to choose exactly where to dispatch, especially between physics substeps.

The manager belongs to one simulation thread. It uses the caller's Timeline, which must outlive it. A network extension can hand incoming values to that thread at a defined boundary. A global or shared manager would require ownership and synchronization rules for registration, delivery, and shutdown. A lock around the queue alone would leave the game state exposed to whichever thread invokes the callbacks.

## What priority means in this version

One pass samples the Timeline once. It runs events whose due time is at or before that sample. It orders them by earliest due time, then highest priority for equal due times, then insertion order. A follow-up raised during dispatch uses that pass's sampled time. A paused Timeline keeps future events waiting, while already-due events can run when the caller dispatches.

For example, if a low priority event is due at 10 and a high priority event is due at 11, dispatch at 11 runs the earlier event first. If both are due at 11, high priority runs first. This preserves chronology while letting gameplay rank events at the same simulation time. A different policy could let high priority jump ahead of any ready event. That would let an urgent reset preempt a backlog, but it could change the order of effects already due and let normal events wait indefinitely if high priority work keeps arriving. Decide which behavior the game needs before relying on priority to resolve competing interactions.

The prototype limits each pass to 1,024 events by default. Events beyond that budget remain queued. The limit bounds event count, while callback duration and queue size can still grow independently. Recursive dispatch throws. If a handler throws, the current event has been removed and earlier effects remain applied. Other queued events are available for a later pass. Callers should treat the exception as an update failure because a partially handled event cannot be retried safely in general.

## What to decide together

1. Which game types are common enough for both teammates to share, and which stay in each game? Confirm the fields with an example for input, collision, death, and spawn.
2. Will registrations normally last for a whole world, or come and go with objects? That determines whether manual removal is manageable.
3. Where should the game dispatch? Trace a pit contact and a collectible contact in one physics substep. Decide how to prevent an old contact from rewarding a player after respawn.
4. Does priority break same-time ties, or should it preempt older ready work? Write down the expected result for one concrete pair before implementing the game rule.

The next integration slice is one existing pit-to-spawn path. Verify that actual pit contact moves the player to the designated spawn, clears the same state as today, and does so once. That checks the game contract through the queue. The current [CTest cases](../tests/EventManagerTests.cpp) check scheduling, owned values, subscription changes, follow-ups, and failure behavior through the manager's public interface using a manual clock. Network transport, replay, and the four production gameplay event types belong to later slices.
