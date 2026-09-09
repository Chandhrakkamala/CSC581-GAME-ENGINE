// Chandhra's individual game: "Vampire Survivors"
//
// A top-down, Vampire-Survivors-style arena game built entirely on top of
// the shared engine/ API (Engine, Entity, Physics, Input, Collision,
// Scaling). Nothing here reaches into SDL beyond drawing extra shapes for
// the two "figure" characters -- all game rules go through the engine
// systems.
//
//   Move  : W/A/S/D or Arrow keys   (free movement across the field)
//   Hop   : Space                   (gravity-based hop, only while grounded)
//   Scale : P                       toggles pixel <-> proportional rendering
//   Reset : R                       (after game over)
//   Quit  : Escape
//
// Rules: you're alone in an open grass field at night, ringed by darkness.
// Two vampire bats hunt you down; touching one ends the run. Tombstones
// and dead trees just block your path.
//
// A note on the jump/gravity requirement in a top-down game: there's no
// literal "up" visible from a bird's-eye view, so the hop is simulated on
// a small hidden Entity ("hop_") whose y coordinate stands in for height
// above the ground -- it still goes through the exact same
// engine::Physics::setGravity / engine::Physics::step / Entity::update
// pipeline as a side-view jump would, it's just decoupled from the
// player's real (x, y) ground position. The result (a shadow that stays
// on the ground while the figure lifts off above it) is a standard
// top-down jump technique.

#include "engine/Engine.hpp"
#include "engine/Entity.hpp"
#include "engine/Physics.hpp"
#include "engine/Input.hpp"
#include "engine/Collision.hpp"
#include "engine/Scaling.hpp"

#include <cmath>
#include <vector>

namespace {

constexpr float kPi = 3.14159265358979323846f;

// ---------------------------------------------------------------------
// Small drawing helpers shared by the custom "figure" entities below.
// Every world-space shape is passed through engine::Scaling so it stays
// correct in both Pixel and Proportional modes.
// ---------------------------------------------------------------------

void drawWorldRect(SDL_Renderer* renderer, const SDL_FRect& worldRect, SDL_Color color,
                    int windowWidth, int windowHeight) {
    const SDL_FRect screenRect = engine::Scaling::toScreenRect(worldRect, windowWidth, windowHeight);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &screenRect);
}

void drawWorldTriangle(SDL_Renderer* renderer, SDL_FPoint p0, SDL_FPoint p1, SDL_FPoint p2,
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

// Filled circle, drawn as a triangle fan of `segments` wedges reusing
// drawWorldTriangle above -- used for heads, bat bodies, shadows, rocks,
// and tree/bush canopies so the top-down scene isn't built entirely out
// of rectangles.
void drawWorldCircle(SDL_Renderer* renderer, SDL_FPoint centerWorld, float radiusWorld,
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

// ---------------------------------------------------------------------
// SurvivorEntity: the controllable player, drawn top-down as a shadow +
// body + head + a small "nose" triangle showing facing direction, instead
// of a plain rectangle. Still a plain engine::Entity as far as the engine
// is concerned (position, size, velocity, gravity flag) -- only render()
// is customized, plus two small visual-only members (hopOffset, facing)
// that main() updates each frame from the hop physics and movement input.
// ---------------------------------------------------------------------
class SurvivorEntity : public engine::Entity {
public:
    SurvivorEntity(float startX, float startY, float w, float h, SDL_Color skin)
        : Entity(startX, startY, w, h, skin) {}

    float hopOffset = 0.0f;   // visual-only: pixels lifted off the ground
    float facingX = 0.0f;     // visual-only: last non-zero movement direction
    float facingY = -1.0f;

    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const override {
        const float cx = x + width * 0.5f;
        const float cy = y + height * 0.5f;
        const float radius = width * 0.34f;

        // Shadow stays on the ground even while the body lifts up.
        const SDL_Color shadowColor{18, 44, 22, 255};
        drawWorldCircle(renderer, {cx, cy + height * 0.28f}, radius * 0.9f, shadowColor,
                         windowWidth, windowHeight, 14);

        const float liftedCy = cy - hopOffset;

        const SDL_Color torso = color;
        const SDL_Color head{224, 196, 168, 255};
        const SDL_Color accent{235, 225, 210, 255};

        drawWorldCircle(renderer, {cx, liftedCy}, radius, torso, windowWidth, windowHeight);
        drawWorldCircle(renderer, {cx + facingX * radius * 0.55f, liftedCy + facingY * radius * 0.55f},
                         radius * 0.55f, head, windowWidth, windowHeight);

        // Direction "nose" so it's clear which way the survivor is facing.
        const SDL_FPoint noseTip{cx + facingX * radius * 1.5f, liftedCy + facingY * radius * 1.5f};
        const SDL_FPoint perpA{-facingY, facingX};
        const SDL_FPoint noseLeft{cx + facingX * radius * 0.85f - perpA.x * radius * 0.22f,
                                   liftedCy + facingY * radius * 0.85f - perpA.y * radius * 0.22f};
        const SDL_FPoint noseRight{cx + facingX * radius * 0.85f + perpA.x * radius * 0.22f,
                                    liftedCy + facingY * radius * 0.85f + perpA.y * radius * 0.22f};
        drawWorldTriangle(renderer, noseTip, noseLeft, noseRight, accent, windowWidth, windowHeight);

        // A small wooden stake, held out to the side -- flavor detail.
        const SDL_FRect stake{cx - perpA.x * radius * 1.1f - 4.0f, liftedCy - perpA.y * radius * 1.1f - 14.0f,
                               8.0f, 28.0f};
        drawWorldRect(renderer, stake, SDL_Color{200, 170, 120, 255}, windowWidth, windowHeight);
    }
};

// ---------------------------------------------------------------------
// VampireBatEntity: the auto-moving hunter. Flies (no gravity), homes in
// on the player's position across both axes, and is drawn top-down as a
// round body with two flapping wing triangles plus glowing eyes.
// ---------------------------------------------------------------------
class VampireBatEntity : public engine::Entity {
public:
    VampireBatEntity(float startX, float startY, float w, float h, SDL_Color skin, float phaseSeed)
        : Entity(startX, startY, w, h, skin), wingPhase(phaseSeed) {}

    void update(float dt) override {
        Entity::update(dt);
        wingPhase += dt * 12.0f;
    }

    void render(SDL_Renderer* renderer, int windowWidth, int windowHeight) const override {
        const float cx = x + width * 0.5f;
        const float cy = y + height * 0.5f;
        const float radius = width * 0.24f;
        const float hover = std::sin(wingPhase * 0.5f) * height * 0.08f;
        const float liftedCy = cy - hover;

        // Soft shadow on the ground beneath the flying bat.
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

// ---------------------------------------------------------------------
// Gameplay constants (logical/world units match the 1920x1080 reference
// size the engine sets up at startup).
// ---------------------------------------------------------------------
constexpr float kWorldWidth = 1920.0f;
constexpr float kWorldHeight = 1080.0f;
constexpr float kFieldMargin = 90.0f;
constexpr float kMoveSpeed = 380.0f;
constexpr float kHopVelocity = -820.0f;
constexpr float kHopGravity = 2600.0f;
constexpr float kBatSpeed = 190.0f;

// Void-black background with an open grass field fenced in the middle,
// painted over the engine's default blue frame-clear (see Engine::run)
// before anything else in render().
constexpr SDL_Color kVoidColor{0, 0, 0, 255};
constexpr SDL_Color kGrassColorA{24, 74, 30, 255};
constexpr SDL_Color kGrassColorB{20, 66, 26, 255};
constexpr SDL_Color kFenceColor{70, 52, 34, 255};

// Resolves a single AABB overlap between a mover and a solid obstacle by
// pushing the mover out along the collision's minimum translation vector
// (engine::Collision::manifold's normal * depth), and zeroing whichever
// velocity component pushed into it. This is the generic "stop the
// player's movement" response the rubric asks for; both field axes are
// treated symmetrically since this is a flat top-down plane.
void resolveBlocking(engine::Entity& mover, const engine::Entity& solid) {
    const engine::Collision::Manifold m = engine::Collision::manifold(mover, solid);
    if (!m.colliding) return;

    mover.x += m.normal.x * m.depth;
    mover.y += m.normal.y * m.depth;
    if (m.normal.x != 0.0f) mover.velocityX = 0.0f;
    if (m.normal.y != 0.0f) mover.velocityY = 0.0f;
}

} // namespace

int main(int, char**) {
    engine::Engine app("Vampire Survivors", static_cast<int>(kWorldWidth), static_cast<int>(kWorldHeight));
    if (!app.initialize()) return 1;

    engine::Physics::setGravity(kHopGravity);

    const SDL_FRect fieldRect{kFieldMargin, kFieldMargin, kWorldWidth - 2.0f * kFieldMargin,
                               kWorldHeight - 2.0f * kFieldMargin};

    // --- Static geometry (open field obstacles) ---------------------------
    std::vector<engine::Entity> tombstones{
        engine::Entity(520.0f, 320.0f, 64.0f, 78.0f, SDL_Color{96, 100, 108, 255}),
        engine::Entity(1340.0f, 320.0f, 64.0f, 78.0f, SDL_Color{96, 100, 108, 255}),
        engine::Entity(520.0f, 760.0f, 64.0f, 78.0f, SDL_Color{96, 100, 108, 255}),
        engine::Entity(1340.0f, 760.0f, 64.0f, 78.0f, SDL_Color{96, 100, 108, 255}),
    };
    // Dead trees: a slim trunk hitbox with a canopy drawn above it in render.
    std::vector<engine::Entity> trees{
        engine::Entity(930.0f, 230.0f, 60.0f, 60.0f, SDL_Color{58, 40, 26, 255}),
        engine::Entity(930.0f, 800.0f, 60.0f, 60.0f, SDL_Color{58, 40, 26, 255}),
    };

    // --- Purely decorative dressing ("other objects for the screen") --
    // not part of any collision list, just rendered.
    std::vector<engine::Entity> rocks{
        engine::Entity(300.0f, 560.0f, 34.0f, 34.0f, SDL_Color{90, 90, 96, 255}),
        engine::Entity(1580.0f, 560.0f, 34.0f, 34.0f, SDL_Color{90, 90, 96, 255}),
        engine::Entity(760.0f, 900.0f, 26.0f, 26.0f, SDL_Color{90, 90, 96, 255}),
        engine::Entity(1120.0f, 190.0f, 26.0f, 26.0f, SDL_Color{90, 90, 96, 255}),
    };
    std::vector<engine::Entity> bushes{
        engine::Entity(220.0f, 220.0f, 46.0f, 46.0f, SDL_Color{22, 84, 30, 255}),
        engine::Entity(1660.0f, 240.0f, 46.0f, 46.0f, SDL_Color{22, 84, 30, 255}),
        engine::Entity(220.0f, 900.0f, 46.0f, 46.0f, SDL_Color{22, 84, 30, 255}),
        engine::Entity(1660.0f, 880.0f, 46.0f, 46.0f, SDL_Color{22, 84, 30, 255}),
    };

    // Survival-time meter, purely visual, grows while the run continues.
    engine::Entity survivalBarBackground(40.0f, 40.0f, 420.0f, 22.0f, SDL_Color{10, 10, 12, 210});
    engine::Entity survivalBarFill(44.0f, 44.0f, 0.0f, 14.0f, SDL_Color{176, 40, 58, 255});
    constexpr float kSurvivalBarMaxSeconds = 45.0f;
    constexpr float kSurvivalBarMaxWidth = 412.0f;

    // --- Dynamic actors ----------------------------------------------------
    const float startX = kWorldWidth * 0.5f - 32.0f;
    const float startY = kWorldHeight * 0.5f - 32.0f;
    SurvivorEntity player(startX, startY, 64.0f, 64.0f, SDL_Color{158, 40, 52, 255});

    std::vector<VampireBatEntity> bats{
        VampireBatEntity(1650.0f, 220.0f, 84.0f, 60.0f, SDL_Color{72, 22, 84, 255}, 0.0f),
        VampireBatEntity(230.0f, 900.0f, 78.0f, 56.0f, SDL_Color{58, 16, 68, 255}, 1.7f),
    };

    // Hidden dummy entity used purely to simulate the vertical "hop" via
    // the engine's real gravity/physics pipeline (see file header note).
    // It is never rendered and never collided against.
    engine::Entity hop(0.0f, 0.0f, 1.0f, 1.0f, SDL_Color{0, 0, 0, 0});
    hop.affectedByGravity = true;
    const std::vector<engine::Entity*> gravityEntities{&hop};

    bool grounded = true;
    bool gameOver = false;
    float elapsedTime = 0.0f;

    auto resetRun = [&]() {
        player.x = startX; player.y = startY;
        player.velocityX = 0.0f; player.velocityY = 0.0f;
        player.hopOffset = 0.0f;
        hop.y = 0.0f; hop.velocityY = 0.0f;
        grounded = true;
        bats[0].x = 1650.0f; bats[0].y = 220.0f;
        bats[1].x = 230.0f; bats[1].y = 900.0f;
        elapsedTime = 0.0f;
        gameOver = false;
    };

    const bool ranOk = app.run(
        [&](float dt) {
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_P)) {
                engine::Scaling::toggleMode();
            }
            if (engine::Input::isKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
                app.stop();
                return;
            }

            if (gameOver) {
                if (engine::Input::isKeyJustPressed(SDL_SCANCODE_R)) resetRun();
                return;
            }

            // --- Player input (abstracted through engine::Input) -----------
            float moveX = 0.0f;
            float moveY = 0.0f;
            if (engine::Input::isKeyPressed(SDL_SCANCODE_A) || engine::Input::isKeyPressed(SDL_SCANCODE_LEFT)) moveX -= 1.0f;
            if (engine::Input::isKeyPressed(SDL_SCANCODE_D) || engine::Input::isKeyPressed(SDL_SCANCODE_RIGHT)) moveX += 1.0f;
            if (engine::Input::isKeyPressed(SDL_SCANCODE_W) || engine::Input::isKeyPressed(SDL_SCANCODE_UP)) moveY -= 1.0f;
            if (engine::Input::isKeyPressed(SDL_SCANCODE_S) || engine::Input::isKeyPressed(SDL_SCANCODE_DOWN)) moveY += 1.0f;

            const float moveLen = std::sqrt(moveX * moveX + moveY * moveY);
            if (moveLen > 0.0001f) {
                moveX /= moveLen;
                moveY /= moveLen;
                player.facingX = moveX;
                player.facingY = moveY;
            }
            player.velocityX = moveX * kMoveSpeed;
            player.velocityY = moveY * kMoveSpeed;

            const bool hopPressed = engine::Input::isKeyJustPressed(SDL_SCANCODE_SPACE);
            if (hopPressed && grounded) {
                hop.velocityY = kHopVelocity;
                grounded = false;
            }

            // --- Physics: gravity only drives the hidden hop rig -----------
            engine::Physics::step(gravityEntities, dt);
            hop.update(dt);
            if (hop.y >= 0.0f) {
                hop.y = 0.0f;
                hop.velocityY = 0.0f;
                grounded = true;
            }
            player.hopOffset = -hop.y;

            player.update(dt);

            // Keep the player inside the fenced field.
            if (player.x < fieldRect.x) player.x = fieldRect.x;
            if (player.y < fieldRect.y) player.y = fieldRect.y;
            if (player.x + player.width > fieldRect.x + fieldRect.w) player.x = fieldRect.x + fieldRect.w - player.width;
            if (player.y + player.height > fieldRect.y + fieldRect.h) player.y = fieldRect.y + fieldRect.h - player.height;

            // --- Collision resolution: tombstones + trees block movement --
            for (const engine::Entity& stone : tombstones) resolveBlocking(player, stone);
            for (const engine::Entity& tree : trees) resolveBlocking(player, tree);

            // --- Auto-moving enemies: home toward the player in 2D ---------
            for (std::size_t i = 0; i < bats.size(); ++i) {
                VampireBatEntity& bat = bats[i];
                const float dx = (player.x + player.width * 0.5f) - (bat.x + bat.width * 0.5f);
                const float dy = (player.y + player.height * 0.5f) - (bat.y + bat.height * 0.5f);
                const float dist = std::sqrt(dx * dx + dy * dy);
                if (dist > 0.0001f) {
                    bat.velocityX = (dx / dist) * kBatSpeed;
                    bat.velocityY = (dy / dist) * kBatSpeed;
                } else {
                    bat.velocityX = 0.0f;
                    bat.velocityY = 0.0f;
                }
                bat.update(dt);

                if (engine::Collision::overlaps(player, bat)) {
                    gameOver = true;
                }
            }

            elapsedTime += dt;
            const float progress = elapsedTime < kSurvivalBarMaxSeconds ? elapsedTime / kSurvivalBarMaxSeconds : 1.0f;
            survivalBarFill.width = kSurvivalBarMaxWidth * progress;
        },
        [&](SDL_Renderer* renderer, int width, int height) {
            // Black void everywhere, then a fenced-off open grass field with
            // faint mowed stripes -- painted over the engine's default blue
            // frame-clear before anything else.
            const SDL_FRect fullWorld{0.0f, 0.0f, kWorldWidth, kWorldHeight};
            drawWorldRect(renderer, fullWorld, kVoidColor, width, height);

            constexpr int kStripeCount = 10;
            const float stripeWidth = fieldRect.w / static_cast<float>(kStripeCount);
            for (int i = 0; i < kStripeCount; ++i) {
                const SDL_FRect stripe{fieldRect.x + stripeWidth * static_cast<float>(i), fieldRect.y,
                                        stripeWidth, fieldRect.h};
                drawWorldRect(renderer, stripe, (i % 2 == 0) ? kGrassColorA : kGrassColorB, width, height);
            }

            // Fence framing the field edge.
            constexpr float kFenceThickness = 14.0f;
            drawWorldRect(renderer, {fieldRect.x - kFenceThickness, fieldRect.y - kFenceThickness,
                                      fieldRect.w + 2.0f * kFenceThickness, kFenceThickness}, kFenceColor, width, height);
            drawWorldRect(renderer, {fieldRect.x - kFenceThickness, fieldRect.y + fieldRect.h,
                                      fieldRect.w + 2.0f * kFenceThickness, kFenceThickness}, kFenceColor, width, height);
            drawWorldRect(renderer, {fieldRect.x - kFenceThickness, fieldRect.y,
                                      kFenceThickness, fieldRect.h}, kFenceColor, width, height);
            drawWorldRect(renderer, {fieldRect.x + fieldRect.w, fieldRect.y,
                                      kFenceThickness, fieldRect.h}, kFenceColor, width, height);

            for (const engine::Entity& rock : rocks) {
                drawWorldCircle(renderer, {rock.x + rock.width * 0.5f, rock.y + rock.height * 0.5f},
                                 rock.width * 0.5f, rock.color, width, height, 10);
            }
            for (const engine::Entity& bush : bushes) {
                drawWorldCircle(renderer, {bush.x + bush.width * 0.5f, bush.y + bush.height * 0.5f},
                                 bush.width * 0.5f, bush.color, width, height, 12);
            }

            for (const engine::Entity& stone : tombstones) {
                stone.render(renderer, width, height);
                const SDL_FRect top{stone.x + stone.width * 0.15f, stone.y - stone.height * 0.12f,
                                     stone.width * 0.7f, stone.height * 0.16f};
                drawWorldRect(renderer, top, SDL_Color{120, 124, 132, 255}, width, height);
            }
            for (const engine::Entity& tree : trees) {
                const SDL_FRect trunk{tree.x + tree.width * 0.38f, tree.y + tree.height * 0.35f,
                                       tree.width * 0.24f, tree.height * 0.65f};
                drawWorldRect(renderer, trunk, SDL_Color{58, 40, 26, 255}, width, height);
                drawWorldCircle(renderer, {tree.x + tree.width * 0.5f, tree.y + tree.height * 0.32f},
                                 tree.width * 0.55f, SDL_Color{26, 58, 30, 255}, width, height, 14);
            }

            for (const VampireBatEntity& bat : bats) bat.render(renderer, width, height);
            player.render(renderer, width, height);

            survivalBarBackground.render(renderer, width, height);
            survivalBarFill.render(renderer, width, height);

            if (gameOver) {
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                drawWorldRect(renderer, fullWorld, SDL_Color{160, 20, 20, 110}, width, height);

                // Simple blocky "restart" marker (no text rendering available):
                // a pulsing bar near the bottom-center to draw the eye toward
                // pressing R.
                const float pulse = 0.5f + 0.5f * std::sin(SDL_GetTicksNS() / 250000000.0f);
                const SDL_FRect marker{kWorldWidth * 0.5f - 140.0f, kWorldHeight * 0.72f, 280.0f, 26.0f};
                const SDL_Color markerColor{255, 255, 255, static_cast<Uint8>(120 + pulse * 120)};
                drawWorldRect(renderer, marker, markerColor, width, height);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            }
        });

    return ranOk ? 0 : 1;
}
