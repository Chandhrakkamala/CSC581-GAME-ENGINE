#pragma once
// Vampire Survivors game rules shared by the client and the headless server.
// No drawing code here, so the server can run the bats without a window.
//
// Game design (multiplayer):
//   - Every player is a survivor in the same graveyard and sees every other
//     survivor.
//   - Two SHARED bats chase the nearest player who is alive and not paused.
//   - Each player has their own run: their own death, timer, and restart.
//   - A leaderboard ranks players by the survival time of their current run.
#include "engine/Entity.hpp"
#include "engine/net/Message.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vampire {

// ---------------------------------------------------------------- tuning

constexpr float kWorldWidth = 1920.0f;
constexpr float kWorldHeight = 1080.0f;
constexpr float kFieldMargin = 90.0f;
constexpr float kMoveSpeed = 380.0f;
constexpr float kHopVelocity = -820.0f;
constexpr float kHopGravity = 2600.0f;
constexpr float kBatSpeed = 190.0f;
constexpr float kSurvivorSize = 64.0f;
constexpr float kSurvivalBarMaxSeconds = 45.0f;

// Entity ids: players use the id the server assigns (1, 2, 3, ...);
// bats use ids from this base so they never collide with player ids.
constexpr uint32_t kBatIdBase = 2000;

// ---------------------------------------------------------------- level

SDL_FRect fieldRect();

struct Graveyard {
    std::vector<engine::Entity> tombstones;  // block movement
    std::vector<engine::Entity> trees;       // block movement
    std::vector<engine::Entity> rocks;       // decoration
    std::vector<engine::Entity> bushes;      // decoration
};
// The level never changes, so every client builds it locally; it is never sent.
Graveyard makeGraveyard();

SDL_Color playerColor(uint32_t playerId);
SDL_FPoint spawnPoint(uint32_t playerId);

// ---------------------------------------------------------------- player status

// Game-specific player data, carried in EntityState::extra (the engine does
// not interpret it). Example: "fx=1 fy=0 hop=12.5 alive=1 paused=0 time=23.4 speed=2"
struct PlayerStatus {
    float facingX = 0.0f;
    float facingY = -1.0f;
    float hop = 0.0f;              // how high the survivor is hopping (for drawing)
    bool alive = true;
    bool paused = false;
    double survivalSeconds = 0.0;  // current run
    double speed = 1.0;            // this player's time scale (shown on the leaderboard)
};

std::string encodeStatus(const PlayerStatus& status);
PlayerStatus decodeStatus(const std::string& extra);

bool isBat(const engine::net::EntityState& state);

// ---------------------------------------------------------------- bats

// The two shared bats. Each tick, every bat flies toward the nearest player
// who is alive and not paused. With nobody to chase, bats return to their
// spawn points. Runs on the server (client-server and hybrid peer-to-peer)
// or locally in offline mode.
class BatSwarm {
public:
    BatSwarm();

    void reset();
    // players: entity states whose `extra` holds an encoded PlayerStatus.
    void update(float dt, const std::vector<engine::net::EntityState>& players);
    std::vector<engine::net::EntityState> states() const;

    // For tests: which player bat `index` is chasing, if any.
    std::optional<uint32_t> targetOf(std::size_t index) const;

private:
    struct Bat {
        engine::net::EntityState state;
        float spawnX = 0.0f, spawnY = 0.0f;
        std::optional<uint32_t> target;
    };
    std::vector<Bat> bats_;
};

// True if the survivor touches the bat (the same overlap test the
// single-player game used).
bool touches(const engine::Entity& survivor, const engine::net::EntityState& bat);

// Pushes `mover` out of `solid` (tombstones and trees block movement).
void resolveBlocking(engine::Entity& mover, const engine::Entity& solid);

} // namespace vampire
