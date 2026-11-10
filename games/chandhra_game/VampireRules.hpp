#pragma once
// Vampire Survivors (Milestone 4) - the rules that are decided by an
// AUTHORITY, expressed as events. Used by the headless server and, offline, by
// the client itself, so both run the same code.
//
//   judge     Looks at each player's reported state (position, hop height,
//             spawn protection) and raises CollisionEvent when it is in a
//             death zone, under the spinning stick, or touching a bat.
//   Collision -> DeathEvent (cause "pit" / "grave" / "stick" / "bat")
//   Death     -> SpawnEvent (kind "survivor", at the spawn point it goes to)
//   night director
//             The level's own bats leave a player who is standing still alone.
//             After `idleSeconds` (known from the InputEvents the clients send)
//             the director raises SpawnEvent (kind "guide:<player>"): a
//             character appears next to that player and asks them, with a
//             sound, to move. The moment they move the director raises
//             DeathEvent for the guide (cause "released"), it vanishes, and
//             the level's bats chase the moving player again.
//
// In a networked game the Death and Spawn events are raised on the server
// only, and the engine's NetworkEventBridge broadcasts them. Clients never
// decide a death; they react to it (VampireGame).
#include "VampireWorld.hpp"
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/event/SceneState.hpp"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace vampire {

// The authority's record of every player's deaths. Events are announcements
// that can be lost (the server repeats them for about one second and queues
// have limits), so the same facts also ride in the world snapshot under this id:
// a client that missed a Death/Spawn, joined late or reconnected catches up
// from it. Format of `extra`: "rules d<id>=<deaths> s<id>=<x>:<y> ...".
inline constexpr uint32_t kRulesStateId = 0x80000400u;

struct RulesConfig {
    std::function<void(const std::string&)> log;   // optional: the server prints what the director does
    double idleSeconds = 3.0;         // standing still this long attracts a bat
    double batCooldownSeconds = 1.0;  // per player, after a guide is released
    std::size_t maxBats = 8;          // all bats together
    double immuneSeconds = 2.0;       // after a death: longer than a client waits (1.5 s) before it recovers a lost Death from the baseline
};

class GameRules final : public engine::event::StateProvider {
public:
    GameRules(engine::event::EventManager& events, VampireWorld& world, RulesConfig config = {});
    ~GameRules() override;
    GameRules(const GameRules&) = delete;
    GameRules& operator=(const GameRules&) = delete;

    // Once per simulation tick on the simulation thread, AFTER the world has
    // simulated (so the bats and the stick are where this tick put them).
    // Raises events; the caller dispatches them.
    void update(double nowSeconds, const std::vector<engine::net::EntityState>& players);

    std::size_t deathsJudged() const { return deaths_; }
    bool hasGuide(uint32_t player) const;
    std::size_t rejectedInputs() const { return rejectedInputs_; }
    // The record described at kRulesStateId, to publish with the shared objects.
    engine::net::EntityState baseline() const;
    bool isIdle(uint32_t player) const;
    double idleFor(uint32_t player) const;

    // Game state that lives outside the Scene, for replay snapshots.
    std::vector<std::string> capture() override;
    void restore(const std::vector<std::string>& lines) override;

private:
    struct Watch {
        bool seen = false;
        bool idle = true;
        float axisX = 0, axisY = 0;
        bool paused = false;          // watching a kill-cam: not in the live world
        double idleSince = 0, lastBat = -1e9, immuneUntil = -1e9;
    };

    void onInput(const engine::event::InputEvent& e);
    void onCollision(const engine::event::CollisionEvent& e);
    void onDeath(const engine::event::DeathEvent& e);
    void onSpawn(const engine::event::SpawnEvent& e);
    void direct(const engine::net::EntityState& p, Watch& w);
    void judge(const engine::net::EntityState& p, Watch& w);
    uint32_t allocateBat();
    void release(uint32_t player);
    void updateCalm();

    engine::event::EventManager& events_;
    VampireWorld& world_;
    RulesConfig config_;
    std::vector<engine::event::EventManager::SubscriptionId> subscriptions_;
    std::map<uint32_t, Watch> watch_;
    std::map<uint32_t, std::size_t> deathCount_;                       // player -> deaths judged
    std::map<uint32_t, std::pair<float, float>> lastSpawn_;           // player -> where they respawned
    std::size_t rejectedInputs_ = 0;
    std::map<uint32_t, uint32_t> guides_;   // guide id -> the player it speaks to
    double now_ = 0;
    uint32_t nextBat_ = kBatIdBase + 3;
    std::uint64_t serial_ = 0;   // numbers spawned bats, so their positions vary deterministically
    std::size_t deaths_ = 0;
};

} // namespace vampire
