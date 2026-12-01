#pragma once
// Brick Breaker (Milestone 5, Section 4): constants and game objects.
//
// Everything is in a fixed 1280x720 view; the window letterboxes it.
// Every object below lives in an engine::memory::PoolAllocator owned by
// BreakerGame: the game never calls new/delete for them.

#include <SDL3/SDL.h>

#include <cstdint>

namespace breaker {

// ---- view ---------------------------------------------------------------------
inline constexpr float kViewWidth = 1280.0f;
inline constexpr float kViewHeight = 720.0f;
inline constexpr float kHudHeight = 56.0f;
inline constexpr float kPlayTop = 64.0f;            // the ceiling the ball bounces off

// ---- bricks ---------------------------------------------------------------------
inline constexpr int kBrickRows = 8;
inline constexpr int kBrickColumns = 14;
inline constexpr int kBrickCount = kBrickRows * kBrickColumns;
inline constexpr float kBrickWidth = 80.0f;
inline constexpr float kBrickHeight = 24.0f;
inline constexpr float kBrickGap = 4.0f;
inline constexpr float kBricksTop = 110.0f;
inline constexpr int kToughRows = 2;                // the top rows take two hits
// Top row first: colour and points per row.
inline constexpr SDL_Color kRowColor[kBrickRows] = {
    {230, 60, 60, 255},  {240, 130, 40, 255}, {240, 200, 60, 255}, {90, 200, 90, 255},
    {60, 190, 210, 255}, {80, 120, 230, 255}, {150, 90, 220, 255}, {210, 90, 180, 255}};
inline constexpr int kRowPoints[kBrickRows] = {80, 70, 60, 50, 40, 30, 20, 10};

// ---- paddle ---------------------------------------------------------------------
inline constexpr float kPaddleWidth = 140.0f;
inline constexpr float kPaddleHeight = 16.0f;
inline constexpr float kPaddleY = 650.0f;
inline constexpr float kPaddleSpeed = 1000.0f;      // px per second: crosses the view in ~1.2 s
inline constexpr float kMaxBounceAngle = 1.05f;     // radians (60 degrees) at the paddle's edge

// ---- ball -------------------------------------------------------------------------
inline constexpr float kBallSize = 14.0f;
inline constexpr float kBallStartSpeed = 430.0f;    // px per second
inline constexpr float kBallMaxSpeed = 700.0f;
inline constexpr float kSpeedUpPerBrick = 4.0f;
inline constexpr float kMaxStep = 6.0f;             // px per physics sub-step: no tunnelling
inline constexpr int kStartLives = 3;

// ---- special moves (Section 2: chords and sequences) --------------------------
inline constexpr float kCatchTime = 6.0f;           // A + D: the next ball that lands sticks
inline constexpr float kCatchCooldown = 8.0f;
inline constexpr float kDashDistance = 180.0f;      // A, A  or  D, D
inline constexpr float kDashCooldown = 0.6f;

// ---- power-ups --------------------------------------------------------------------
inline constexpr float kPowerUpChance = 0.18f;      // per broken brick
inline constexpr float kPowerUpWidth = 40.0f;
inline constexpr float kPowerUpHeight = 18.0f;
inline constexpr float kPowerUpFallSpeed = 200.0f;
inline constexpr float kGrowTime = 10.0f;
inline constexpr float kGrowFactor = 1.5f;
inline constexpr float kSlowTime = 8.0f;
inline constexpr float kSlowFactor = 0.65f;
inline constexpr float kMultiSpread = 0.45f;        // radians between the split balls

// ---- debris -----------------------------------------------------------------------
inline constexpr float kDebrisLife = 0.6f;
inline constexpr float kDebrisGravity = 900.0f;

// ---- objects ----------------------------------------------------------------------
struct Brick {
    int row = 0, column = 0;
    float x = 0, y = 0;
    int hitsLeft = 1, maxHits = 1;
    SDL_FRect box() const { return {x, y, kBrickWidth, kBrickHeight}; }
};

struct Ball {
    float x = 0, y = 0;                             // top-left
    float vx = 0, vy = -1;                          // direction; scaled to the current speed
    bool stuck = false;                             // resting on the paddle
    float stuckOffset = 0;                          // ball centre minus paddle centre
    SDL_FRect box() const { return {x, y, kBallSize, kBallSize}; }
};

enum class PowerUpKind : std::uint8_t { Grow, Multi, Slow };

struct PowerUp {
    PowerUpKind kind = PowerUpKind::Grow;
    float x = 0, y = 0;
    SDL_FRect box() const { return {x, y, kPowerUpWidth, kPowerUpHeight}; }
};

struct Debris {
    float x = 0, y = 0, vx = 0, vy = 0;
    float age = 0;
    SDL_Color color{255, 255, 255, 255};
};

struct Paddle {
    float centre = kViewWidth * 0.5f;
    float move = 0;                                 // -1, 0, +1 from move_x input
    float growLeft = 0;                             // seconds
    float catchLeft = 0, catchCooldown = 0;
    float dashCooldown = 0, dashTrail = 0, dashFromCentre = 0;
    float width() const { return growLeft > 0 ? kPaddleWidth * kGrowFactor : kPaddleWidth; }
    float left() const { return centre - width() * 0.5f; }
    SDL_FRect box() const { return {left(), kPaddleY, width(), kPaddleHeight}; }
};

} // namespace breaker
