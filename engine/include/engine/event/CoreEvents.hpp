#pragma once
// NEW (Milestone 4). The four engine-level gameplay events and the replay
// control events. Payloads are game-independent: IDs, short strings and
// numbers only (no pointers, so queued events never dangle).
#include "engine/event/EventRegistry.hpp"
#include "engine/object/Scene.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <utility>

namespace engine::event {

// A player did something. `action` is a game-defined name ("jump", "move_x",
// "fire"); value is 1/0 for press/release or an analog amount.
struct InputEvent {
    std::uint32_t playerId = 0;
    std::string action;
    float value = 1.0f;
};

// Two objects started overlapping. Raised by the authority that detects it.
struct CollisionEvent {
    std::uint64_t a = 0, b = 0;
};

// An object died. `killer` is 0 when there is none (pit, timer).
struct DeathEvent {
    std::uint64_t entity = 0;
    std::uint64_t killer = 0;
    std::string cause;
};

// An object should appear (new enemy, respawned player, pickup).
struct SpawnEvent {
    std::uint64_t entity = 0;
    std::string kind;
    float x = 0, y = 0;
};

// ---- replay control (Role::Control: never recorded) --------------------------
struct StartRecordingEvent {};
struct StopRecordingEvent {};
struct StartPlaybackEvent {};
struct StopPlaybackEvent {};
struct PlaybackControlEvent {
    double speed = 1.0;   // simulation frames per live frame (clamped 0.1 .. 8)
    bool paused = false;
};

// Registers the four gameplay events and the replay control events.
//   Input      ToServer  Cause
//   Collision  Local     Effect   (the server detects it; it is not broadcast)
//   Death      ToClients Effect   (only the server may announce a death)
//   Spawn      ToClients Effect
void registerCoreEvents(EventTypeRegistry& registry);

// Generic helper: raises CollisionEvent once when two objects that both have
// Transform + Collider start overlapping, and not again until they separate.
// O(n^2) over the colliders; fine for the scene sizes this engine targets.
class EventManager;
class CollisionEventSystem {
public:
    // Returns the number of events raised.
    std::size_t update(object::Scene& scene, EventManager& events);
    void reset() { touching_.clear(); }
private:
    std::set<std::pair<std::uint64_t, std::uint64_t>> touching_;
};

// Generic helper: turns changes in a set of named actions into InputEvents, so
// the game loop never hands raw key state to game code. Call once per frame.
class InputEventSystem {
public:
    explicit InputEventSystem(std::uint32_t playerId) : playerId_(playerId) {}
    // Raises an InputEvent only when `value` differs from the last one seen.
    // Returns true if an event was raised.
    bool set(EventManager& events, const std::string& action, float value);
    // Milestone 5: raises an InputEvent every time, for one-shot actions
    // (chords, sequences, taps) that set() would swallow as "unchanged".
    // Does not touch the values set() remembers.
    void trigger(EventManager& events, const std::string& action, float value = 1.0f);
    std::uint32_t playerId() const noexcept { return playerId_; }
    void setPlayerId(std::uint32_t id) noexcept { playerId_ = id; }
    // Forget what was last seen, so the next set() raises again. Call after a
    // period in which input was suppressed (e.g. a replay played).
    void reset() { last_.clear(); }
private:
    std::uint32_t playerId_;
    std::map<std::string, float> last_;
};

} // namespace engine::event
