#pragma once
// Space Invaders (Milestone 5, Section 3): constants and game objects.
//
// Everything is in a fixed 1280x720 view; the window letterboxes it.
// Every object below lives in an engine::memory::PoolAllocator owned by
// InvadersGame: the game never calls new/delete for them.

#include <SDL3/SDL.h>

#include <cstdint>

namespace invaders {

// ---- view ---------------------------------------------------------------------
inline constexpr float kViewWidth = 1280.0f;
inline constexpr float kViewHeight = 720.0f;
inline constexpr float kHudHeight = 56.0f;
inline constexpr float kGroundY = 690.0f;          // red line; alien bullets stop here

// ---- player (Nyx, the cat) ---------------------------------------------------------
inline constexpr float kPlayerWidth = 56.0f;
inline constexpr float kPlayerHeight = 56.0f;
inline constexpr float kPlayerY = kGroundY - kPlayerHeight - 6.0f;
inline constexpr float kPlayerSpeed = 380.0f;      // px per second
inline constexpr int kStartLives = 3;
inline constexpr float kRespawnGrace = 1.5f;       // seconds of invulnerability after a hit

// ---- special moves (Section 2: chords and sequences) --------------------------
inline constexpr float kShieldTime = 2.0f;         // A + D
inline constexpr float kShieldCooldown = 5.0f;
inline constexpr float kDashDistance = 170.0f;     // A, A  or  D, D
inline constexpr float kDashCooldown = 0.6f;
inline constexpr float kSpreadCooldown = 2.5f;     // A + D + Space
inline constexpr float kSpreadAngle = 0.32f;       // radians either side of straight up

// ---- aliens (Bigfella) ----------------------------------------------------------------
inline constexpr int kAlienRows = 5;
inline constexpr int kAlienColumns = 11;
inline constexpr int kAlienCount = kAlienRows * kAlienColumns;
inline constexpr float kAlienWidth = 50.0f;
inline constexpr float kAlienHeight = 46.0f;
inline constexpr float kCellWidth = 64.0f;
inline constexpr float kCellHeight = 52.0f;
inline constexpr float kFormationTop = 96.0f;
inline constexpr float kStepX = 12.0f;             // sideways step
inline constexpr float kStepDown = 22.0f;          // drop at an edge
inline constexpr float kEdgeMargin = 24.0f;
inline constexpr float kSlowestStep = 0.55f;       // seconds per step with 55 aliens
inline constexpr float kFastestStep = 0.04f;       // with the last alien
inline constexpr float kInvasionY = kPlayerY - 8.0f;  // an alien this low: game over

// Row 0 is the top. Points and tint per row, like the original's alien ranks.
inline constexpr int kRowPoints[kAlienRows] = {30, 20, 20, 10, 10};
inline constexpr SDL_Color kRowTint[kAlienRows] = {
    {120, 255, 120, 255}, {110, 235, 255, 255}, {110, 235, 255, 255}, {255, 110, 255, 255}, {255, 110, 255, 255}};

// ---- bullets ----------------------------------------------------------------------
inline constexpr float kBulletWidth = 4.0f;
inline constexpr float kBulletHeight = 16.0f;
inline constexpr float kPlayerBulletSpeed = 760.0f;
inline constexpr float kAlienBulletSpeed = 300.0f;
inline constexpr int kMaxAlienBullets = 3;
inline constexpr float kAlienFireMin = 0.5f;       // seconds between alien shots
inline constexpr float kAlienFireMax = 1.3f;

// ---- bunkers ----------------------------------------------------------------------
inline constexpr int kBunkerCount = 4;
inline constexpr float kBlockSize = 8.0f;
inline constexpr int kBunkerColumns = 12;          // 96 px wide
inline constexpr int kBunkerRows = 8;              // 64 px tall
inline constexpr float kBunkerTop = 520.0f;

// ---- explosions ----------------------------------------------------------------------
inline constexpr float kExplosionTime = 0.35f;

// ---- objects ----------------------------------------------------------------------
struct Alien {
    int row = 0, column = 0;
    float x = 0, y = 0;                            // top-left
    SDL_FRect box() const { return {x, y, kAlienWidth, kAlienHeight}; }
};

enum class Owner : std::uint8_t { Player, Alien };

struct Bullet {
    Owner owner = Owner::Player;
    float x = 0, y = 0;                            // top-left
    float vx = 0, vy = 0;
    SDL_FRect box() const { return {x, y, kBulletWidth, kBulletHeight}; }
};

struct BunkerBlock {
    float x = 0, y = 0;
    SDL_FRect box() const { return {x, y, kBlockSize, kBlockSize}; }
};

struct Explosion {
    float x = 0, y = 0;                            // centre
    float age = 0;
    SDL_Color color{255, 255, 255, 255};
    float size = 40.0f;
};

struct Player {
    float x = (kViewWidth - kPlayerWidth) * 0.5f;
    float move = 0;                                // -1, 0, +1 from move_x input
    bool facingLeft = false;
    float shieldLeft = 0, shieldCooldown = 0;      // seconds
    float dashCooldown = 0, spreadCooldown = 0;
    float grace = 0;                               // after losing a life
    float dashTrail = 0;                           // for the afterimage
    float dashFromX = 0;
    SDL_FRect box() const { return {x, kPlayerY, kPlayerWidth, kPlayerHeight}; }
};

} // namespace invaders
