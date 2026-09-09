#include "CyberpunkEscape.hpp"

#include "engine/Collision.hpp"
#include "engine/Input.hpp"
#include "engine/Physics.hpp"
#include "engine/Scaling.hpp"

#include <algorithm>

namespace {
constexpr float kLevelWidth = 1920.0f;
constexpr float kLevelHeight = 1080.0f;
constexpr float kPlayerSpawnX = 120.0f;
constexpr float kPlayerSpawnY = 916.0f;
constexpr float kPlayerSpeed = 320.0f;
constexpr float kJumpVelocity = -650.0f;
constexpr float kDroneSpeed = 150.0f;

const SDL_Color kCyborgColor{88, 240, 255, 255};
const SDL_Color kDroneColor{255, 72, 137, 255};
const SDL_Color kPlatformColor{42, 53, 80, 255};
const SDL_Color kExitInactiveColor{255, 193, 66, 255};
const SDL_Color kExitCompleteColor{72, 255, 164, 255};

SDL_FRect scaleRect(const SDL_FRect& logicalRect, int windowWidth, int windowHeight) {
    return engine::Scaling::toScreenRect(logicalRect, windowWidth, windowHeight);
}

void fillRect(SDL_Renderer* renderer, const SDL_FRect& logicalRect, SDL_Color color,
              int windowWidth, int windowHeight) {
    SDL_FRect screenRect = scaleRect(logicalRect, windowWidth, windowHeight);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &screenRect);
}
} // namespace

namespace raghav_game {

CyberpunkEscape::CyberpunkEscape(engine::Engine& app)
    : app_(app),
      player_(kPlayerSpawnX, kPlayerSpawnY, 48.0f, 64.0f, kCyborgColor),
      drone_(dronePatrolLeft_, 636.0f, 56.0f, 64.0f, kDroneColor),
      exitTerminal_(1760.0f, 620.0f, 48.0f, 80.0f, kExitInactiveColor),
      platforms_{{0.0f, 980.0f, 1920.0f, 100.0f, kPlatformColor},
                 {320.0f, 840.0f, 280.0f, 40.0f, kPlatformColor},
                 {720.0f, 700.0f, 300.0f, 40.0f, kPlatformColor},
                 {1100.0f, 560.0f, 300.0f, 40.0f, kPlatformColor},
                 {1500.0f, 700.0f, 360.0f, 40.0f, kPlatformColor}} {
    player_.affectedByGravity = true;
    engine::Physics::setGravity(980.0f);
    resetLevel();
}

void CyberpunkEscape::update(float deltaSeconds) {
    if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
        app_.stop();
        return;
    }
    if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) engine::Scaling::toggleMode();
    if (engine::Input::isKeyJustPressed(SDL_SCANCODE_R)) resetLevel();
    if (completed_) return;

    updatePlayer(deltaSeconds);
    updateDrone(deltaSeconds);

    if (engine::Collision::overlaps(player_, drone_)) {
        resetLevel();
        return;
    }
    if (engine::Collision::overlaps(player_, exitTerminal_)) {
        completed_ = true;
        player_.velocityX = 0.0f;
        player_.velocityY = 0.0f;
        exitTerminal_.color = kExitCompleteColor;
    }
}

void CyberpunkEscape::updatePlayer(float deltaSeconds) {
    player_.velocityX = 0.0f;
    if (engine::Input::isKeyPressed(SDL_SCANCODE_A) || engine::Input::isKeyPressed(SDL_SCANCODE_LEFT)) {
        player_.velocityX -= kPlayerSpeed;
    }
    if (engine::Input::isKeyPressed(SDL_SCANCODE_D) || engine::Input::isKeyPressed(SDL_SCANCODE_RIGHT)) {
        player_.velocityX += kPlayerSpeed;
    }
    if (grounded_ && (engine::Input::isKeyJustPressed(SDL_SCANCODE_SPACE) ||
                      engine::Input::isKeyJustPressed(SDL_SCANCODE_W) ||
                      engine::Input::isKeyJustPressed(SDL_SCANCODE_UP))) {
        player_.velocityY = kJumpVelocity;
        grounded_ = false;
    }

    const SDL_FRect previousPlayerBounds = player_.bounds();
    engine::Physics::step({&player_}, deltaSeconds);
    player_.update(deltaSeconds);
    player_.x = std::clamp(player_.x, 0.0f, kLevelWidth - player_.width);
    resolvePlatformLandings(previousPlayerBounds);

    if (player_.y > kLevelHeight) resetLevel();
}

void CyberpunkEscape::updateDrone(float deltaSeconds) {
    drone_.x += droneDirection_ * kDroneSpeed * deltaSeconds;
    if (drone_.x <= dronePatrolLeft_) {
        drone_.x = dronePatrolLeft_;
        droneDirection_ = 1.0f;
    } else if (drone_.x + drone_.width >= dronePatrolRight_) {
        drone_.x = dronePatrolRight_ - drone_.width;
        droneDirection_ = -1.0f;
    }
}

void CyberpunkEscape::resolvePlatformLandings(const SDL_FRect& previousPlayerBounds) {
    grounded_ = false;
    const float previousBottom = previousPlayerBounds.y + previousPlayerBounds.h;
    const float currentBottom = player_.y + player_.height;

    for (const engine::Entity& platform : platforms_) {
        const SDL_FRect platformBounds = platform.bounds();
        const bool horizontallyOverlaps = player_.x < platformBounds.x + platformBounds.w &&
                                          player_.x + player_.width > platformBounds.x;
        const bool fellThroughTop = player_.velocityY >= 0.0f &&
                                    previousBottom <= platformBounds.y &&
                                    currentBottom >= platformBounds.y;
        if (horizontallyOverlaps && fellThroughTop) {
            player_.y = platformBounds.y - player_.height;
            player_.velocityY = 0.0f;
            grounded_ = true;
            return;
        }
    }
}

void CyberpunkEscape::resetLevel() {
    player_.x = kPlayerSpawnX;
    player_.y = kPlayerSpawnY;
    player_.velocityX = 0.0f;
    player_.velocityY = 0.0f;
    drone_.x = dronePatrolLeft_;
    droneDirection_ = 1.0f;
    grounded_ = true;
    completed_ = false;
    exitTerminal_.color = kExitInactiveColor;
}

void CyberpunkEscape::render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const {
    // Decorative skyline blocks keep the room legible without introducing asset dependencies.
    fillRect(renderer, {80.0f, 140.0f, 180.0f, 360.0f}, {24, 38, 72, 255}, windowWidth, windowHeight);
    fillRect(renderer, {1450.0f, 120.0f, 280.0f, 390.0f}, {24, 38, 72, 255}, windowWidth, windowHeight);
    fillRect(renderer, {270.0f, 430.0f, 18.0f, 230.0f}, {255, 65, 165, 255}, windowWidth, windowHeight);
    fillRect(renderer, {1430.0f, 320.0f, 18.0f, 250.0f}, {79, 218, 255, 255}, windowWidth, windowHeight);

    for (const engine::Entity& platform : platforms_) platform.render(renderer, windowWidth, windowHeight);
    exitTerminal_.render(renderer, windowWidth, windowHeight);
    drone_.render(renderer, windowWidth, windowHeight);
    player_.render(renderer, windowWidth, windowHeight);

    if (completed_) renderCompletionOverlay(renderer, windowWidth, windowHeight);
}

void CyberpunkEscape::renderCompletionOverlay(SDL_Renderer* renderer, int windowWidth, int windowHeight) const {
    fillRect(renderer, {590.0f, 100.0f, 740.0f, 180.0f}, {18, 96, 72, 255}, windowWidth, windowHeight);
    fillRect(renderer, {620.0f, 130.0f, 680.0f, 120.0f}, {72, 255, 164, 255}, windowWidth, windowHeight);

    SDL_FPoint textScale{1.0f, 1.0f};
    if (engine::Scaling::mode() == engine::Scaling::Mode::Proportional) {
        textScale = engine::Scaling::proportionalFactors(windowWidth, windowHeight);
    }

    // SDL_RenderDebugText uses renderer scale, unlike the rectangle helpers above.
    SDL_SetRenderScale(renderer, textScale.x, textScale.y);
    SDL_SetRenderDrawColor(renderer, 12, 36, 42, 255);
    SDL_RenderDebugText(renderer, 820.0f, 150.0f, "ESCAPE COMPLETE");
    SDL_RenderDebugText(renderer, 830.0f, 205.0f, "PRESS R TO RESTART");
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

} // namespace raghav_game
