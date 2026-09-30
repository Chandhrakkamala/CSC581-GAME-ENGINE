#pragma once
// Drawing for Vampire Survivors (client only). The shapes are the original
// single-player drawings, moved here unchanged except for two additions:
//   - SurvivorEntity::caught, so a caught player is drawn solid red,
//   - VampireBatEntity::advanceWings, so bats received from the network
//     (whose positions come from the server) still flap locally.
#include "engine/Entity.hpp"
#include "engine/Scaling.hpp"

#include <SDL3/SDL.h>
#include <cmath>

namespace vampire {

constexpr float kPi = 3.14159265358979323846f;

inline void drawWorldRect(SDL_Renderer* renderer, const SDL_FRect& worldRect, SDL_Color color,
                          int windowWidth, int windowHeight) {
    const SDL_FRect screenRect = engine::Scaling::toScreenRect(worldRect, windowWidth, windowHeight);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &screenRect);
}

inline void drawWorldTriangle(SDL_Renderer* renderer, SDL_FPoint p0, SDL_FPoint p1, SDL_FPoint p2,
                              SDL_Color color, int windowWidth, int windowHeight) {
    const SDL_FPoint s0 = engine::Scaling::toScreenPoint(p0, windowWidth, windowHeight);
    const SDL_FPoint s1 = engine::Scaling::toScreenPoint(p1, windowWidth, windowHeight);
    const SDL_FPoint s2 = engine::Scaling::toScreenPoint(p2, windowWidth, windowHeight);
    const SDL_FColor c{color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
    const SDL_Vertex verts[3] = {
        {s0, c, {0.0f, 0.0f}},
        {s1, c, {0.0f, 0.0f}},
        {s2, c, {0.0f, 0.0f}},
    };
    SDL_RenderGeometry(renderer, nullptr, verts, 3, nullptr, 0);
}

inline void drawWorldCircle(SDL_Renderer* renderer, SDL_FPoint centerWorld, float radiusWorld,
                            SDL_Color color, int windowWidth, int windowHeight, int segments = 16) {
    const float step = (2.0f * kPi) / static_cast<float>(segments);
    for (int i = 0; i < segments; ++i) {
        const float a0 = step * static_cast<float>(i);
        const float a1 = step * static_cast<float>(i + 1);
        const SDL_FPoint p0{centerWorld.x + std::cos(a0) * radiusWorld, centerWorld.y + std::sin(a0) * radiusWorld};
        const SDL_FPoint p1{centerWorld.x + std::cos(a1) * radiusWorld, centerWorld.y + std::sin(a1) * radiusWorld};
        drawWorldTriangle(renderer, centerWorld, p0, p1, color, windowWidth, windowHeight);
    }
}

class SurvivorEntity : public engine::Entity {
public:
    SurvivorEntity(float startX, float startY, float w, float h, SDL_Color skin)
        : Entity(startX, startY, w, h, skin) {}

    float hopOffset = 0.0f;
    float facingX = 0.0f;
    float facingY = -1.0f;
    bool caught = false;  // caught by a bat: drawn solid red, standing still

    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const override {
        const float cx = x + width * 0.5f;
        const float cy = y + height * 0.5f;
        const float radius = width * 0.34f;

        const SDL_Color shadowColor{18, 44, 22, 255};
        drawWorldCircle(renderer, {cx, cy + height * 0.28f}, radius * 0.9f, shadowColor,
                        windowWidth, windowHeight, 14);

        const float liftedCy = cy - hopOffset;

        const SDL_Color caughtRed{210, 20, 20, 255};
        const SDL_Color torso = caught ? caughtRed : color;
        const SDL_Color head = caught ? caughtRed : SDL_Color{224, 196, 168, 255};
        const SDL_Color accent = caught ? SDL_Color{120, 10, 10, 255} : SDL_Color{235, 225, 210, 255};

        drawWorldCircle(renderer, {cx, liftedCy}, radius, torso, windowWidth, windowHeight);
        drawWorldCircle(renderer, {cx + facingX * radius * 0.55f, liftedCy + facingY * radius * 0.55f},
                        radius * 0.55f, head, windowWidth, windowHeight);

        const SDL_FPoint noseTip{cx + facingX * radius * 1.5f, liftedCy + facingY * radius * 1.5f};
        const SDL_FPoint perpA{-facingY, facingX};
        const SDL_FPoint noseLeft{cx + facingX * radius * 0.85f - perpA.x * radius * 0.22f,
                                  liftedCy + facingY * radius * 0.85f - perpA.y * radius * 0.22f};
        const SDL_FPoint noseRight{cx + facingX * radius * 0.85f + perpA.x * radius * 0.22f,
                                   liftedCy + facingY * radius * 0.85f + perpA.y * radius * 0.22f};
        drawWorldTriangle(renderer, noseTip, noseLeft, noseRight, accent, windowWidth, windowHeight);

        const SDL_FRect stake{cx - perpA.x * radius * 1.1f - 4.0f, liftedCy - perpA.y * radius * 1.1f - 14.0f,
                              8.0f, 28.0f};
        drawWorldRect(renderer, stake, caught ? caughtRed : SDL_Color{200, 170, 120, 255}, windowWidth, windowHeight);
    }
};

class VampireBatEntity : public engine::Entity {
public:
    VampireBatEntity(float startX, float startY, float w, float h, SDL_Color skin, float phaseSeed)
        : Entity(startX, startY, w, h, skin), wingPhase(phaseSeed) {}

    void update(float dt) override {
        Entity::update(dt);
        advanceWings(dt);
    }

    // Flap without moving: used when the position comes from the network.
    void advanceWings(float dt) { wingPhase += dt * 12.0f; }

    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const override {
        const float cx = x + width * 0.5f;
        const float cy = y + height * 0.5f;
        const float radius = width * 0.24f;
        const float hover = std::sin(wingPhase * 0.5f) * height * 0.08f;
        const float liftedCy = cy - hover;

        drawWorldCircle(renderer, {cx, cy + height * 0.3f}, radius * 0.8f, SDL_Color{14, 10, 22, 255},
                        windowWidth, windowHeight, 12);

        const float flap = std::sin(wingPhase) * width * 0.35f;
        const SDL_FPoint wingLeftBase{cx - radius * 0.6f, liftedCy};
        const SDL_FPoint wingLeftTip{cx - width * 0.62f, liftedCy - flap};
        const SDL_FPoint wingLeftBack{cx - radius * 0.3f, liftedCy + radius * 0.9f};

        const SDL_FPoint wingRightBase{cx + radius * 0.6f, liftedCy};
        const SDL_FPoint wingRightTip{cx + width * 0.62f, liftedCy - flap};
        const SDL_FPoint wingRightBack{cx + radius * 0.3f, liftedCy + radius * 0.9f};

        drawWorldTriangle(renderer, wingLeftBase, wingLeftTip, wingLeftBack, color, windowWidth, windowHeight);
        drawWorldTriangle(renderer, wingRightBase, wingRightTip, wingRightBack, color, windowWidth, windowHeight);

        drawWorldCircle(renderer, {cx, liftedCy}, radius, color, windowWidth, windowHeight);

        const SDL_Color eyeColor{255, 40, 40, 255};
        drawWorldCircle(renderer, {cx - radius * 0.35f, liftedCy - radius * 0.1f}, radius * 0.16f, eyeColor,
                        windowWidth, windowHeight, 8);
        drawWorldCircle(renderer, {cx + radius * 0.35f, liftedCy - radius * 0.1f}, radius * 0.16f, eyeColor,
                        windowWidth, windowHeight, 8);
    }

private:
    float wingPhase;
};

} // namespace vampire
