#include "RelicRun.hpp"

#include "engine/Collision.hpp"
#include "engine/Input.hpp"
#include "engine/Physics.hpp"
#include "engine/Scaling.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace {
constexpr float kLevelWidth = 1920.0f;
constexpr float kLevelHeight = 1080.0f;
constexpr float kPlayerSpawnX = 100.0f;
constexpr float kPlayerSpawnY = 916.0f;
constexpr float kPlayerSpeed = 320.0f;
constexpr float kJumpVelocity = -650.0f;
constexpr float kPatrolSpeed = 135.0f;
constexpr float kPatrolLeft = 820.0f;
constexpr float kPatrolRight = 1100.0f;

constexpr SDL_Color kMajorSurface{145, 67, 50, 255};
constexpr SDL_Color kRoomFrame{165, 79, 57, 255};
constexpr SDL_Color kSecondaryPlatform{126, 98, 56, 255};
constexpr SDL_Color kExplorer{74, 225, 255, 255};
constexpr SDL_Color kEnemy{255, 154, 46, 255};
constexpr SDL_Color kFire{255, 79, 18, 255};
constexpr SDL_Color kFireCore{255, 230, 46, 255};
constexpr SDL_Color kRelic{255, 214, 43, 255};
constexpr SDL_Color kDoorLocked{255, 45, 40, 255};
constexpr SDL_Color kDoorUnlocked{55, 255, 105, 255};
constexpr SDL_Color kJewelCyan{36, 230, 255, 255};
constexpr SDL_Color kJewelGreen{116, 244, 142, 255};
constexpr SDL_Color kJewelAmber{255, 186, 56, 255};

constexpr std::array<SDL_Color, 4> kJewelColors{
    kJewelCyan, kJewelGreen, kJewelAmber, kJewelCyan,
};

SDL_FRect screenRect(const SDL_FRect& logicalRect, int windowWidth, int windowHeight) {
    return engine::Scaling::toScreenRect(logicalRect, windowWidth, windowHeight);
}

void fillRect(SDL_Renderer* renderer, const SDL_FRect& logicalRect, SDL_Color color,
              int windowWidth, int windowHeight) {
    const SDL_FRect rect = screenRect(logicalRect, windowWidth, windowHeight);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &rect);
}

void debugText(SDL_Renderer* renderer, SDL_FPoint position, const char* text, SDL_Color color,
               int windowWidth, int windowHeight) {
    SDL_FPoint scale{1.0f, 1.0f};
    if (engine::Scaling::mode() == engine::Scaling::Mode::Proportional) {
        scale = engine::Scaling::proportionalFactors(windowWidth, windowHeight);
    }
    SDL_SetRenderScale(renderer, scale.x, scale.y);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer, position.x, position.y, text);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}
} // namespace

namespace raghav_game {

RelicRun::RelicRun(engine::Engine& app)
    : app_(app),
      player_(kPlayerSpawnX, kPlayerSpawnY, 48.0f, 64.0f, kExplorer),
      patrolEnemy_(kPatrolLeft, 756.0f, 52.0f, 64.0f, kEnemy),
      relic_(1135.0f, 202.0f, 40.0f, 56.0f, kRelic),
      exitDoor_(1740.0f, 884.0f, 56.0f, 96.0f, kDoorLocked),
      platforms_{{0.0f, 980.0f, 1920.0f, 100.0f, kMajorSurface},
                 // Each pair is mirrored around x = 960. The central patrol shelf is
                 // deliberately the only long platform, giving the room a focal point.
                 {240.0f, 840.0f, 140.0f, 40.0f, kSecondaryPlatform},
                 {490.0f, 840.0f, 140.0f, 40.0f, kMajorSurface},
                 {780.0f, 820.0f, 360.0f, 40.0f, kSecondaryPlatform},
                 {1290.0f, 840.0f, 140.0f, 40.0f, kMajorSurface},
                 {1540.0f, 840.0f, 140.0f, 40.0f, kSecondaryPlatform},
                 {340.0f, 700.0f, 140.0f, 40.0f, kMajorSurface},
                 {1130.0f, 700.0f, 140.0f, 40.0f, kSecondaryPlatform},
                 {1440.0f, 700.0f, 140.0f, 40.0f, kMajorSurface},
                 {450.0f, 570.0f, 140.0f, 40.0f, kSecondaryPlatform},
                 {760.0f, 570.0f, 120.0f, 40.0f, kMajorSurface},
                 {1040.0f, 570.0f, 120.0f, 40.0f, kMajorSurface},
                 {1330.0f, 570.0f, 140.0f, 40.0f, kSecondaryPlatform},
                 {250.0f, 420.0f, 120.0f, 40.0f, kSecondaryPlatform},
                 {570.0f, 420.0f, 140.0f, 40.0f, kMajorSurface},
                 {900.0f, 420.0f, 120.0f, 40.0f, kSecondaryPlatform},
                 {1210.0f, 420.0f, 140.0f, 40.0f, kMajorSurface},
                 {1550.0f, 420.0f, 120.0f, 40.0f, kSecondaryPlatform},
                 {700.0f, 270.0f, 120.0f, 40.0f, kSecondaryPlatform},
                 {900.0f, 270.0f, 120.0f, 40.0f, kMajorSurface},
                 {1100.0f, 270.0f, 120.0f, 40.0f, kSecondaryPlatform}},
      fireHazards_{{680.0f, 932.0f, 88.0f, 48.0f, kFire},
                    {1500.0f, 932.0f, 88.0f, 48.0f, kFire}},
      jewels_{{296.0f, 800.0f, 28.0f, 28.0f, kJewelColors[0]},
              {1596.0f, 800.0f, 28.0f, 28.0f, kJewelColors[0]},
              {376.0f, 660.0f, 28.0f, 28.0f, kJewelColors[1]},
              {1496.0f, 660.0f, 28.0f, 28.0f, kJewelColors[1]},
              {1206.0f, 660.0f, 28.0f, 28.0f, kJewelColors[2]},
              {486.0f, 530.0f, 28.0f, 28.0f, kJewelColors[3]},
              {806.0f, 530.0f, 28.0f, 28.0f, kJewelColors[2]},
              {1406.0f, 530.0f, 28.0f, 28.0f, kJewelColors[3]},
              {1126.0f, 530.0f, 28.0f, 28.0f, kJewelColors[0]},
              {296.0f, 380.0f, 28.0f, 28.0f, kJewelColors[0]},
              {606.0f, 380.0f, 28.0f, 28.0f, kJewelColors[1]},
              {946.0f, 380.0f, 28.0f, 28.0f, kJewelColors[2]},
              {1286.0f, 380.0f, 28.0f, 28.0f, kJewelColors[1]},
              {1596.0f, 380.0f, 28.0f, 28.0f, kJewelColors[0]},
              {946.0f, 230.0f, 28.0f, 28.0f, kJewelColors[3]}} {
    player_.affectedByGravity = true;
    engine::Physics::setGravity(980.0f);
    resetLevel();
}

void RelicRun::update(float deltaSeconds) {
    if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
        app_.stop();
        return;
    }
    if (engine::Input::isKeyJustPressed(SDL_SCANCODE_R)) {
        resetLevel();
        return;
    }
    if (state_.completed()) return;

    if (updatePlayer(deltaSeconds)) return;
    if (!networked_) updatePatrol(deltaSeconds);

    if ((!networked_ && engine::Collision::overlaps(player_, patrolEnemy_)) ||
        (networked_ && remotePatrol_ && engine::Collision::overlaps(player_, *remotePatrol_))) {
        resetLevel();
        return;
    }
    for (const engine::Entity& fire : fireHazards_) {
        if (engine::Collision::overlaps(player_, fire)) {
            resetLevel();
            return;
        }
    }
    for (engine::Entity& jewel : jewels_) {
        if (jewel.color.a != 0 && engine::Collision::overlaps(player_, jewel)) {
            state_.collectJewel();
            jewel.color.a = 0;
        }
    }
    if (!state_.hasRelic() && engine::Collision::overlaps(player_, relic_)) {
        state_.collectRelic();
        relic_.color.a = 0;
        exitDoor_.color = kDoorUnlocked;
    }
    if (engine::Collision::overlaps(player_, exitDoor_)) {
        state_.tryExit();
        if (state_.completed()) {
            player_.velocityX = 0.0f;
            player_.velocityY = 0.0f;
        }
    }
}

bool RelicRun::updatePlayer(float deltaSeconds) {
    if (standingOn_ != 0) {
        for (const MovingPlatform& platform : movingPlatforms_) {
            if (platform.id == standingOn_) {
                player_.x += platform.dx;
                player_.y += platform.dy;
                break;
            }
        }
    }
    player_.velocityX = 0.0f;
    if (engine::Input::isKeyPressed(SDL_SCANCODE_A) ||
        engine::Input::isKeyPressed(SDL_SCANCODE_LEFT)) {
        player_.velocityX -= kPlayerSpeed;
    }
    if (engine::Input::isKeyPressed(SDL_SCANCODE_D) ||
        engine::Input::isKeyPressed(SDL_SCANCODE_RIGHT)) {
        player_.velocityX += kPlayerSpeed;
    }
    if (grounded_ && (engine::Input::isKeyJustPressed(SDL_SCANCODE_SPACE) ||
                      engine::Input::isKeyJustPressed(SDL_SCANCODE_W) ||
                      engine::Input::isKeyJustPressed(SDL_SCANCODE_UP))) {
        player_.velocityY = kJumpVelocity;
        grounded_ = false;
    }

    const SDL_FRect previousBounds = player_.bounds();
    engine::Physics::step({&player_}, deltaSeconds);
    player_.update(deltaSeconds);
    player_.x = std::clamp(player_.x, 0.0f, kLevelWidth - player_.width);
    resolvePlatformLandings(previousBounds);
    if (player_.y > kLevelHeight) {
        resetLevel();
        return true;
    }
    return false;
}

void RelicRun::updatePatrol(float deltaSeconds) {
    patrolEnemy_.x += patrolDirection_ * kPatrolSpeed * deltaSeconds;
    if (patrolEnemy_.x <= kPatrolLeft) {
        patrolEnemy_.x = kPatrolLeft;
        patrolDirection_ = 1.0f;
    } else if (patrolEnemy_.x + patrolEnemy_.width >= kPatrolRight) {
        patrolEnemy_.x = kPatrolRight - patrolEnemy_.width;
        patrolDirection_ = -1.0f;
    }
}

void RelicRun::resolvePlatformLandings(const SDL_FRect& previousBounds) {
    grounded_ = false;
    standingOn_ = 0;
    const float previousBottom = previousBounds.y + previousBounds.h;
    const float currentBottom = player_.y + player_.height;
    for (const engine::Entity& platform : platforms_) {
        const SDL_FRect bounds = platform.bounds();
        const bool horizontallyOverlaps = player_.x < bounds.x + bounds.w &&
                                          player_.x + player_.width > bounds.x;
        const bool landedOnTop = player_.velocityY >= 0.0f &&
                                 previousBottom <= bounds.y && currentBottom >= bounds.y;
        if (horizontallyOverlaps && landedOnTop) {
            player_.y = bounds.y - player_.height;
            player_.velocityY = 0.0f;
            grounded_ = true;
            return;
        }
    }
    for (const MovingPlatform& platform : movingPlatforms_) {
        const SDL_FRect bounds = platform.entity.bounds();
        const bool horizontallyOverlaps = player_.x < bounds.x + bounds.w &&
                                          player_.x + player_.width > bounds.x;
        const bool landedOnTop = player_.velocityY >= 0.0f &&
                                 previousBottom <= bounds.y + 2.0f && currentBottom >= bounds.y;
        if (horizontallyOverlaps && landedOnTop) {
            player_.y = bounds.y - player_.height;
            player_.velocityY = 0.0f;
            grounded_ = true;
            standingOn_ = platform.id;
            return;
        }
    }
}

void RelicRun::setPlayerId(uint32_t id) {
    if (id == 0 || id == playerId_) return;
    playerId_ = id;
    const std::array<SDL_Color, 4> colors{{kExplorer, {255, 130, 215, 255},
                                            {170, 255, 110, 255}, {255, 210, 100, 255}}};
    player_.color = colors[(id - 1) % colors.size()];
    player_.x = kPlayerSpawnX + static_cast<float>((id - 1) % 5) * 75.0f;
    player_.y = kPlayerSpawnY;
    player_.velocityX = player_.velocityY = 0.0f;
    grounded_ = true;
}

void RelicRun::setRemoteWorld(std::vector<engine::Entity> players,
                              std::vector<MovingPlatform> platforms,
                              std::optional<engine::Entity> patrol) {
    networked_ = true;
    for (MovingPlatform& next : platforms) {
        for (const MovingPlatform& old : movingPlatforms_) {
            if (next.id == old.id) {
                next.dx = next.entity.x - old.entity.x;
                next.dy = next.entity.y - old.entity.y;
                break;
            }
        }
    }
    remotePlayers_ = std::move(players);
    movingPlatforms_ = std::move(platforms);
    remotePatrol_ = std::move(patrol);
}

void RelicRun::resetLevel() {
    state_.reset();
    player_.x = kPlayerSpawnX + static_cast<float>(playerId_ == 0 ? 0 : (playerId_ - 1) % 5) * 75.0f;
    player_.y = kPlayerSpawnY;
    player_.velocityX = 0.0f;
    player_.velocityY = 0.0f;
    patrolEnemy_.x = kPatrolLeft;
    patrolDirection_ = 1.0f;
    relic_.color = kRelic;
    exitDoor_.color = kDoorLocked;
    for (size_t index = 0; index < jewels_.size(); ++index) {
        jewels_[index].color = kJewelColors[index % kJewelColors.size()];
    }
    grounded_ = true;
    standingOn_ = 0;
}

void RelicRun::render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const {
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);

    // The frame is visual only; platforms define the playable Level 1 route.
    fillRect(renderer, {30.0f, 145.0f, 1860.0f, 44.0f}, kRoomFrame, windowWidth, windowHeight);
    fillRect(renderer, {30.0f, 145.0f, 64.0f, 835.0f}, kRoomFrame, windowWidth, windowHeight);
    fillRect(renderer, {1826.0f, 145.0f, 64.0f, 835.0f}, kRoomFrame, windowWidth, windowHeight);
    for (const engine::Entity& platform : platforms_) {
        platform.render(renderer, windowWidth, windowHeight);
    }
    for (const MovingPlatform& platform : movingPlatforms_) {
        platform.entity.render(renderer, windowWidth, windowHeight);
    }
    for (const engine::Entity& fire : fireHazards_) {
        fire.render(renderer, windowWidth, windowHeight);
        fillRect(renderer, {fire.x + 24.0f, fire.y + 12.0f, 40.0f, 36.0f}, kFireCore, windowWidth, windowHeight);
    }
    exitDoor_.render(renderer, windowWidth, windowHeight);
    if (!state_.hasRelic()) {
        relic_.render(renderer, windowWidth, windowHeight);
    }
    for (const engine::Entity& jewel : jewels_) {
        if (jewel.color.a != 0) {
            jewel.render(renderer, windowWidth, windowHeight);
        }
    }
    if (networked_) {
        if (remotePatrol_) remotePatrol_->render(renderer, windowWidth, windowHeight);
    } else {
        patrolEnemy_.render(renderer, windowWidth, windowHeight);
    }
    for (const engine::Entity& remote : remotePlayers_) {
        remote.render(renderer, windowWidth, windowHeight);
    }
    player_.render(renderer, windowWidth, windowHeight);
    renderHud(renderer, windowWidth, windowHeight);
    if (state_.completed()) {
        renderCompletionOverlay(renderer, windowWidth, windowHeight);
    }
}

void RelicRun::renderHud(SDL_Renderer* renderer, int windowWidth, int windowHeight) const {
    const bool proportional = engine::Scaling::mode() == engine::Scaling::Mode::Proportional;
    const char* scaleText = proportional ? "SCALE: PROPORTIONAL" : "SCALE: PIXEL";
    const char* relicText = state_.hasRelic()
                                ? "RELIC: FOUND - EXIT UNLOCKED"
                                : "RELIC: FIND THE GOLDEN RELIC - EXIT LOCKED";
    char scoreText[32];
    std::snprintf(scoreText, sizeof(scoreText), "JEWELS: %d / %zu", state_.jewelsCollected(),
                  jewels_.size());
    fillRect(renderer, {70.0f, 28.0f, 650.0f, 72.0f}, {16, 18, 20, 230}, windowWidth, windowHeight);
    debugText(renderer, {90.0f, 45.0f}, relicText, state_.hasRelic() ? kDoorUnlocked : kRelic, windowWidth, windowHeight);
    debugText(renderer, {900.0f, 45.0f}, scoreText, kJewelCyan, windowWidth, windowHeight);
    debugText(renderer, {1510.0f, 45.0f}, scaleText, {210, 220, 225, 255}, windowWidth, windowHeight);
    debugText(renderer, {70.0f, 105.0f}, "A/D MOVE  SPACE JUMP  R RESET  P PAUSE  1/2/3 SPEED  O SCALE", {190, 194, 200, 255}, windowWidth, windowHeight);
}

void RelicRun::renderCompletionOverlay(SDL_Renderer* renderer, int windowWidth, int windowHeight) const {
    fillRect(renderer, {570.0f, 120.0f, 780.0f, 170.0f}, {42, 90, 62, 245}, windowWidth, windowHeight);
    debugText(renderer, {850.0f, 165.0f}, "RELIC RUN COMPLETE", {255, 239, 151, 255}, windowWidth, windowHeight);
    debugText(renderer, {840.0f, 220.0f}, "PRESS R TO EXPLORE AGAIN", {255, 255, 255, 255}, windowWidth, windowHeight);
}

} // namespace raghav_game
