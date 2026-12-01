#pragma once
// Space Invaders rules (Milestone 5, Section 3). No window, no drawing: the
// rules can run in tests and the renderer only reads them.
//
// Engine features used:
//   * engine::memory::PoolAllocator   every alien, bullet, bunker block and
//                                     explosion (Section 1)
//   * engine::input::InputPatternSystem + InputEventSystem
//                                     taps, chords and sequences become
//                                     event::InputEvent (Section 2)
//   * engine::event::EventManager     input and gameplay events (hits, kills)
//
// Controls (bindControls): A/D or arrows move, Space fires (one shot on
// screen at a time). Special moves use keys that already do something alone:
//   A + D            chord     shield (2 s)
//   A + D + Space    chord     spread shot (3 bullets in a fan)
//   A, A  /  D, D    sequence  dash left / right
// (the same with the arrow keys)

#include "InvadersEntities.hpp"

#include "engine/event/EventManager.hpp"
#include "engine/input/InputPatterns.hpp"
#include "engine/memory/PoolAllocator.hpp"

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace engine::event { struct InputEvent; }

namespace invaders {

// Action names carried by event::InputEvent.
inline const std::string kMoveX = "move_x";       // value -1, 0, +1 (InputEventSystem::set)
inline const std::string kFire = "fire";
inline const std::string kShield = "shield";
inline const std::string kSpread = "spread";
inline const std::string kDashLeft = "dash_left";
inline const std::string kDashRight = "dash_right";

// Game events, raised by the collision checks and handled by the rules.
struct AlienDestroyed { int row = 0, column = 0, points = 0; float x = 0, y = 0; };
struct PlayerHit { float x = 0, y = 0; };
struct WaveCleared {};
struct Invaded {};

enum class State { Playing, Won, Lost };

// Binds the game's taps, chords and sequences (see the top of this file).
void bindControls(engine::input::InputPatternSystem& patterns);

class InvadersGame {
public:
    explicit InvadersGame(engine::event::EventManager& events, std::uint32_t seed = 1);
    ~InvadersGame();
    InvadersGame(const InvadersGame&) = delete;
    InvadersGame& operator=(const InvadersGame&) = delete;

    // New wave: formation, bunkers, 3 lives, score 0 (the hi-score stays).
    void reset();
    // One simulation step of `dt` game seconds, then delivers the events it
    // raised. dt = 0 while the engine is paused.
    void update(float dt);

    // Actions (normally reached through InputEvents; public for tests).
    void setMove(float direction);
    bool fire();
    bool spread();
    bool shield();
    bool dash(int direction);

    // ---- queries (renderer, HUD, tests) --------------------------------------------
    State state() const noexcept { return state_; }
    int score() const noexcept { return score_; }
    int hiScore() const noexcept { return hiScore_; }
    int lives() const noexcept { return lives_; }
    int formationFrame() const noexcept { return formationFrame_; }
    const Player& player() const noexcept { return player_; }
    bool shielded() const noexcept { return player_.shieldLeft > 0; }
    bool invulnerable() const noexcept { return shielded() || player_.grace > 0; }
    float stepInterval() const;

    const engine::memory::PoolAllocator<Alien>& aliens() const noexcept { return aliens_; }
    const engine::memory::PoolAllocator<Bullet>& bullets() const noexcept { return bullets_; }
    const engine::memory::PoolAllocator<BunkerBlock>& blocks() const noexcept { return blocks_; }
    const engine::memory::PoolAllocator<Explosion>& explosions() const noexcept { return explosions_; }
    int playerBullets() const;
    int alienBullets() const;

    // Test hooks.
    engine::memory::PoolAllocator<Alien>& aliensForTest() noexcept { return aliens_; }
    Bullet* spawnAlienBulletForTest(float x, float y);
    void setLivesForTest(int lives) { lives_ = lives; }

private:
    void onInput(const engine::event::InputEvent& e);
    void onAlienDestroyed(const AlienDestroyed& e);
    void onPlayerHit(const PlayerHit& e);

    void buildFormation();
    void buildBunkers();
    void stepFormation();
    void alienFire(float dt);
    void moveBullets(float dt);
    void collide();
    void explode(float x, float y, SDL_Color color, float size);
    void finish(State state);
    void resetFireTimer();

    engine::event::EventManager& events_;
    std::vector<engine::event::EventManager::SubscriptionId> subscriptions_;
    std::mt19937 rng_;

    // Section 1: one pool per object type, sized by the designer.
    engine::memory::PoolAllocator<Alien> aliens_;            // exactly one formation (fixed)
    engine::memory::PoolAllocator<Bullet> bullets_;          // grows in chunks during heavy fire
    engine::memory::PoolAllocator<BunkerBlock> blocks_;      // exactly the four bunkers (fixed)
    engine::memory::PoolAllocator<Explosion> explosions_;    // grows, returns empty chunks

    Player player_;
    State state_ = State::Playing;
    int score_ = 0, hiScore_ = 0, lives_ = kStartLives;
    int direction_ = 1;                // formation: +1 right, -1 left
    float stepTimer_ = 0, fireTimer_ = 0;
    int formationFrame_ = 0;

    // Reused every frame (no per-frame allocation once warmed up).
    std::vector<Bullet*> deadBullets_;
    std::vector<BunkerBlock*> deadBlocks_;
};

} // namespace invaders
