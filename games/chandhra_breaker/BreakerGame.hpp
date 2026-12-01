#pragma once
// Brick Breaker rules (Milestone 5, Section 4). No window, no drawing: the
// rules can run in tests and the renderer only reads them.
//
// Engine features used:
//   * engine::memory::PoolAllocator     every brick, ball, power-up and piece
//                                       of debris (Section 1)
//   * engine::input::InputPatternSystem + InputEventSystem
//                                       taps, chords and sequences become
//                                       event::InputEvent (Section 2)
//   * engine::event::EventManager       input and gameplay events
//   * engine::Collision::manifold       ball bounces: which side was hit and
//                                       how far to push the ball back out
//
// Controls (bindControls): A/D or arrows move the paddle, Space launches the
// ball. Special moves use keys that already do something alone:
//   A + D            chord     catch: the next ball that lands on the paddle
//                              sticks; Space relaunches it
//   A, A  /  D, D    sequence  paddle dash left / right
// (the same with the arrow keys)

#include "BreakerEntities.hpp"

#include "engine/event/EventManager.hpp"
#include "engine/input/InputPatterns.hpp"
#include "engine/memory/PoolAllocator.hpp"

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace engine::event { struct InputEvent; }

namespace breaker {

// Action names carried by event::InputEvent.
inline const std::string kMoveX = "move_x";       // value -1, 0, +1 (InputEventSystem::set)
inline const std::string kLaunch = "launch";
inline const std::string kCatch = "catch";
inline const std::string kDashLeft = "dash_left";
inline const std::string kDashRight = "dash_right";

// Game events, raised by the physics and handled by the rules.
struct BrickBroken { int row = 0, points = 0; float x = 0, y = 0; SDL_Color color{}; };
struct BallLost {};                                // the last ball fell
struct PowerUpCaught { PowerUpKind kind = PowerUpKind::Grow; };
struct WallCleared {};

enum class State { Playing, Won, Lost };

// Binds the game's taps, chords and sequences (see the top of this file).
void bindControls(engine::input::InputPatternSystem& patterns);

class BreakerGame {
public:
    explicit BreakerGame(engine::event::EventManager& events, std::uint32_t seed = 1);
    ~BreakerGame();
    BreakerGame(const BreakerGame&) = delete;
    BreakerGame& operator=(const BreakerGame&) = delete;

    // New wall, 3 lives, score 0 (the hi-score stays), a ball on the paddle.
    void reset();
    // One simulation step of `dt` game seconds, then delivers the events it
    // raised. dt = 0 while the engine is paused.
    void update(float dt);

    // Actions (normally reached through InputEvents; public for tests).
    void setMove(float direction);
    bool launch();
    bool armCatch();
    bool dash(int direction);

    // ---- queries (renderer, HUD, tests) --------------------------------------------
    State state() const noexcept { return state_; }
    int score() const noexcept { return score_; }
    int hiScore() const noexcept { return hiScore_; }
    int lives() const noexcept { return lives_; }
    const Paddle& paddle() const noexcept { return paddle_; }
    float slowLeft() const noexcept { return slowLeft_; }
    float speed() const;                           // current ball speed, px per second

    const engine::memory::PoolAllocator<Brick>& bricks() const noexcept { return bricks_; }
    const engine::memory::PoolAllocator<Ball>& balls() const noexcept { return balls_; }
    const engine::memory::PoolAllocator<PowerUp>& powerUps() const noexcept { return powerUps_; }
    const engine::memory::PoolAllocator<Debris>& debris() const noexcept { return debris_; }

    // Test hooks.
    engine::memory::PoolAllocator<Brick>& bricksForTest() noexcept { return bricks_; }
    engine::memory::PoolAllocator<Ball>& ballsForTest() noexcept { return balls_; }
    PowerUp* spawnPowerUpForTest(PowerUpKind kind, float x, float y);
    void setLivesForTest(int lives) { lives_ = lives; }

private:
    void onInput(const engine::event::InputEvent& e);
    void onBrickBroken(const BrickBroken& e);
    void onBallLost();
    void onPowerUpCaught(const PowerUpCaught& e);

    void buildWall();
    Ball* serveBall();                             // a new ball resting on the paddle's centre
    void moveBall(Ball& ball, float dt);           // physics for one ball (y > view height: fell)
    bool bouncePaddle(Ball& ball);
    void hitBrick(Brick& brick);
    void updatePowerUps(float dt);
    void spray(float x, float y, SDL_Color color, int count);
    void finish(State state);
    float pick(float low, float high);

    engine::event::EventManager& events_;
    std::vector<engine::event::EventManager::SubscriptionId> subscriptions_;
    std::mt19937 rng_;

    // Section 1: one pool per object type, sized by the designer.
    engine::memory::PoolAllocator<Brick> bricks_;      // exactly one wall (fixed)
    engine::memory::PoolAllocator<Ball> balls_;        // 2, grows in chunks for multi-ball
    engine::memory::PoolAllocator<PowerUp> powerUps_;  // a few falling at once, grows if needed
    engine::memory::PoolAllocator<Debris> debris_;     // bursts; returns empty chunks

    Paddle paddle_;
    State state_ = State::Playing;
    int score_ = 0, hiScore_ = 0, lives_ = kStartLives;
    float baseSpeed_ = kBallStartSpeed;
    float slowLeft_ = 0;
};

} // namespace breaker
