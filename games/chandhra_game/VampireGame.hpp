#pragma once
// Vampire Survivors (Milestone 4) - the event-driven game logic on both ends.
// No SDL in here, so tests run it headless.
//
//   VampireGame       one player's machine (online client or offline).
//   VampireAuthority  the headless server's rules: reads reported player
//                     states, judges, raises Collision/Death/Spawn events and
//                     lets the engine's NetworkEventBridge broadcast them.
//
// Gameplay is carried by FOUR event types (the engine's core events):
//   Input      the player's keys, as events (the client sends them to the server)
//   Collision  the authority notices a survivor touching a hazard or a bat
//   Death      Collision turns into a death (pit, grave, stick, bat)
//   Spawn      a survivor respawns, or the night director summons a bat
//
// REPLAY has no keys. It is an in-game trigger: the recorder always runs (a
// rolling window of the last few seconds); when YOUR Death/Spawn arrive the
// game plays that window back as a "kill-cam" - the real handlers run again
// with the recorded events - and then control returns to you.
#include "VampireRules.hpp"
#include "VampireWorld.hpp"

#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/event/EventRegistry.hpp"
#include "engine/event/ReplayController.hpp"
#include "engine/event/SceneState.hpp"
#include "engine/net/NetworkEventBridge.hpp"
#include "engine/time/FrameTiming.hpp"
#include "engine/time/Timeline.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vampire {

// Game components that live next to the engine's (Survivor, Bat, sprite,
// stick angle). SceneStateProvider only knows engine components; this one
// makes a restored/recreated object a full game object again.
class VampireStateProvider final : public engine::event::StateProvider {
public:
    explicit VampireStateProvider(VampireWorld& world) : world_(world) {}
    std::vector<std::string> capture() override;
    void restore(const std::vector<std::string>& lines) override;
private:
    VampireWorld& world_;
};

struct GameConfig {
    bool offline = false;                 // no server: this machine also judges
    RulesConfig rules;
    std::uint64_t killCamFrames = 600;    // kill-cam length in frames: 10 s at 60 fps
    std::uint64_t keyframeInterval = 12;  // snapshot every N frames (repairs drift)
};

class VampireGame {
public:
    using Sender = std::function<void(const engine::net::Message&)>;
    // `send` hands an EVENT message to the network session (online only).
    VampireGame(engine::time::Timeline& gameTime, GameConfig config = {}, Sender send = {});
    ~VampireGame();
    VampireGame(const VampireGame&) = delete;
    VampireGame& operator=(const VampireGame&) = delete;

    // Online: the id the server gave us (colour, spawn, event source).
    void assignPlayer(std::uint32_t networkId);
    // Thread-safe: an EVENT message came from the server.
    void receiveEvent(const engine::net::Message& message);
    // Newest network snapshot. Ignored while the kill-cam plays.
    void applySnapshot(const std::vector<engine::net::EntityState>& states);

    // One frame. Contract of the engine's replay loop: network events in, input
    // events raised, then the (live or replayed) simulation frames.
    void tick(float dt, std::int64_t timeUs, const Controls& controls, bool paused);

    // The state to publish to the server. While the kill-cam plays it says
    // "paused" so the server cannot kill a player who is only watching.
    engine::net::EntityState reportedState() const;
    void setSpeed(double speed) { speed_ = speed; }

    VampireWorld& world() { return world_; }
    const VampireWorld& world() const { return world_; }
    engine::event::EventManager& events() { return events_; }
    engine::event::ReplayController& replay() { return replay_; }
    const engine::event::ReplayController& replay() const { return replay_; }
    const engine::event::EventTypeRegistry& registry() const { return registry_; }
    GameRules* rules() { return rules_.get(); }

    bool replaying() const { return replaying_; }
    std::size_t killCams() const { return killCams_; }         // kill-cams started
    std::size_t deathsSeen() const { return deaths_; }
    std::size_t recoveredDeaths() const { return recovered_; }   // deaths learned from the baseline, not from events
    const std::string& lastDeathCause() const { return lastCause_; }
    bool takeGuideCall() { const bool g = guideCall_; guideCall_ = false; return g; }  // a guide asks you to move
    bool takeFlash() { const bool f = flash_; flash_ = false; return f; }  // for the red flash
    double survivalSeconds() const;

private:
    bool ready() const { return config_.offline || world_.networkId() != 0; }
    void raiseInput(const Controls& controls, bool paused);
    void simulate(float dt, std::int64_t timeUs);
    void onInput(const engine::event::InputEvent& e);
    void onDeath(const engine::event::DeathEvent& e);
    void onSpawn(const engine::event::SpawnEvent& e);
    void onPlayback(bool playing);
    void reconcile(const std::string& baselineExtra);

    GameConfig config_;
    engine::event::EventManager events_;
    engine::event::EventTypeRegistry registry_;
    VampireWorld world_;
    engine::event::SceneStateProvider sceneState_;
    VampireStateProvider gameState_;
    std::unique_ptr<GameRules> rules_;     // offline only
    engine::event::ReplayController replay_;
    std::unique_ptr<engine::net::NetworkEventBridge> bridge_;  // online only
    std::unique_ptr<engine::event::InputEventSystem> inputs_;
    Controls controls_;
    bool paused_ = false, replaying_ = false, flash_ = false, guideCall_ = false;
    double speed_ = 1.0;
    engine::net::EntityState frozen_;   // what others see while this player watches the kill-cam
    std::size_t killCams_ = 0, deaths_ = 0, recovered_ = 0;
    // Baseline (see kRulesStateId): deaths of mine the server has counted that I applied.
    bool baselined_ = false;
    std::size_t appliedDeaths_ = 0;
    std::int64_t mismatchSince_ = -1, nowUs_ = 0;
    std::string lastCause_;
};

class VampireAuthority {
public:
    using Broadcast = std::function<void(const engine::net::Message&)>;
    VampireAuthority(VampireWorld& world, Broadcast broadcast, RulesConfig config = {});
    VampireAuthority(const VampireAuthority&) = delete;
    VampireAuthority& operator=(const VampireAuthority&) = delete;

    // Thread-safe: an EVENT message from client `clientId`.
    void receive(std::uint32_t clientId, const engine::net::Message& message);
    // Server simulation tick (simulation thread only). Returns the shared
    // objects (stick + bats) for the snapshot.
    std::vector<engine::net::EntityState> tick(float dt, std::int64_t serverTimeUs,
                                               const std::vector<engine::net::EntityState>& players);
    GameRules& rules() { return rules_; }
    engine::event::EventManager& events() { return events_; }
    engine::net::NetworkEventBridge& bridge() { return *bridge_; }

private:
    VampireWorld& world_;
    engine::time::Timeline real_;
    engine::time::Timeline game_;
    engine::event::EventManager events_;
    engine::event::EventTypeRegistry registry_;
    GameRules rules_;
    std::unique_ptr<engine::net::NetworkEventBridge> bridge_;
};

} // namespace vampire
