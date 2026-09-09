#include "engine/Collision.hpp"
#include "engine/Entity.hpp"
#include "engine/Physics.hpp"
#include "engine/Scaling.hpp"

#include <cmath>
#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr float kEpsilon = 0.0001F;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void expectNear(float actual, float expected, const std::string& message) {
    if (std::fabs(actual - expected) > kEpsilon) {
        throw std::runtime_error(message + ": expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
}

void expectRect(const SDL_FRect& actual, const SDL_FRect& expected, const std::string& message) {
    expectNear(actual.x, expected.x, message + " x");
    expectNear(actual.y, expected.y, message + " y");
    expectNear(actual.w, expected.w, message + " width");
    expectNear(actual.h, expected.h, message + " height");
}

engine::Entity entity(float x, float y, float width, float height) {
    return engine::Entity{x, y, width, height};
}

void collisionReportsInteriorOverlap() {
    const auto first = entity(10.0F, 20.0F, 40.0F, 30.0F);
    const auto second = entity(45.0F, 35.0F, 50.0F, 30.0F);

    expect(engine::Collision::overlaps(first, second),
           "AABBs with a shared interior must overlap");
}

void collisionTreatsContainmentAsOverlap() {
    const auto outer = entity(0.0F, 0.0F, 100.0F, 100.0F);
    const auto inner = entity(25.0F, 25.0F, 10.0F, 10.0F);

    expect(engine::Collision::overlaps(outer, inner),
           "An AABB fully contained by another must overlap");
    expect(engine::Collision::overlaps(inner, outer),
           "AABB overlap must be symmetric");
}

void collisionExcludesTouchingBoundaries() {
    const auto base = entity(0.0F, 0.0F, 20.0F, 20.0F);
    const auto rightEdgeTouching = entity(20.0F, 0.0F, 10.0F, 20.0F);
    const auto cornerTouching = entity(20.0F, 20.0F, 10.0F, 10.0F);

    expect(!engine::Collision::overlaps(base, rightEdgeTouching),
           "Edge contact alone must not count as AABB overlap");
    expect(!engine::Collision::overlaps(base, cornerTouching),
           "Corner contact alone must not count as AABB overlap");
}

void collisionExcludesSeparatedBounds() {
    const auto first = entity(-30.0F, 80.0F, 15.0F, 25.0F);
    const auto second = entity(100.0F, 80.0F, 15.0F, 25.0F);

    expect(!engine::Collision::overlaps(first, second),
           "Separated AABBs must not overlap");
}

SDL_FRect separatedFirstRectangle(const SDL_FRect& first, const SDL_FRect& second) {
    const engine::Collision::Manifold result = engine::Collision::manifold(first, second);
    expect(result.colliding, "A manifold must be produced for overlapping rectangles");
    expect(result.depth > 0.0F, "An overlapping manifold must have a positive separation depth");

    SDL_FRect separated = first;
    separated.x += result.normal.x * result.depth;
    separated.y += result.normal.y * result.depth;
    return separated;
}

void expectManifoldSeparatesFirstRectangle(
    const SDL_FRect& first, const SDL_FRect& second, const std::string& message) {
    const SDL_FRect separated = separatedFirstRectangle(first, second);
    expect(!engine::Collision::overlaps(separated, second),
           message + " must be separated by normal * depth");
}

void manifoldSeparatesOrdinaryOverlap() {
    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{10.0F, 10.0F, 30.0F, 20.0F},
        SDL_FRect{30.0F, 15.0F, 30.0F, 20.0F},
        "Ordinarily overlapping rectangles");
}

void manifoldSeparatesFullContainment() {
    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{25.0F, 25.0F, 10.0F, 10.0F},
        SDL_FRect{0.0F, 0.0F, 100.0F, 100.0F},
        "A rectangle fully contained by another");
}

void manifoldSeparatesEqualCenters() {
    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{25.0F, 25.0F, 50.0F, 50.0F},
        SDL_FRect{0.0F, 0.0F, 100.0F, 100.0F},
        "Rectangles with equal centers");
}

void manifoldSeparatesEachSide() {
    const SDL_FRect center{40.0F, 40.0F, 20.0F, 20.0F};

    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{35.0F, 40.0F, 20.0F, 20.0F}, center,
        "A rectangle overlapping from the left");
    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{45.0F, 40.0F, 20.0F, 20.0F}, center,
        "A rectangle overlapping from the right");
    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{40.0F, 35.0F, 20.0F, 20.0F}, center,
        "A rectangle overlapping from above");
    expectManifoldSeparatesFirstRectangle(
        SDL_FRect{40.0F, 45.0F, 20.0F, 20.0F}, center,
        "A rectangle overlapping from below");
}

void pixelScalingPreservesLogicalCoordinates() {
    engine::Scaling::setMode(engine::Scaling::Mode::Pixel);
    const SDL_FRect logical{240.0F, 135.0F, 96.0F, 54.0F};

    expectRect(engine::Scaling::toScreenRect(logical, 960, 540), logical,
               "Pixel mode must preserve position and size at a smaller window size");
}

void proportionalScalingUsesReferenceCoordinates() {
    engine::Scaling::setMode(engine::Scaling::Mode::Proportional);
    const SDL_FRect logical{240.0F, 135.0F, 96.0F, 54.0F};

    expectRect(engine::Scaling::toScreenRect(logical, 1920, 1080), logical,
               "Proportional mode must preserve the 1920x1080 reference resolution");
}

void proportionalScalingScalesPositionAndSize() {
    engine::Scaling::setMode(engine::Scaling::Mode::Proportional);
    const SDL_FRect logical{240.0F, 135.0F, 96.0F, 54.0F};

    expectRect(engine::Scaling::toScreenRect(logical, 960, 540),
               SDL_FRect{120.0F, 67.5F, 48.0F, 27.0F},
               "Proportional mode must scale position and size together");
}

void proportionalScalingMapsPointsForNonRectangleRendering() {
    engine::Scaling::setMode(engine::Scaling::Mode::Proportional);
    const SDL_FPoint logical{820.0F, 150.0F};

    const SDL_FPoint screen = engine::Scaling::toScreenPoint(logical, 960, 540);
    expectNear(screen.x, 410.0F,
               "Proportional mode must scale a text or marker X coordinate");
    expectNear(screen.y, 75.0F,
               "Proportional mode must scale a text or marker Y coordinate");
}

void proportionalScalingUsesIndependentAxes() {
    engine::Scaling::setMode(engine::Scaling::Mode::Proportional);
    const SDL_FRect logical{400.0F, 200.0F, 100.0F, 80.0F};

    expectRect(engine::Scaling::toScreenRect(logical, 960, 1080),
               SDL_FRect{200.0F, 200.0F, 50.0F, 80.0F},
               "Proportional mode must use the window's horizontal and vertical scales");
}

void scalingModeCanToggleBetweenRequiredModes() {
    engine::Scaling::setMode(engine::Scaling::Mode::Pixel);
    engine::Scaling::toggleMode();
    expect(engine::Scaling::mode() == engine::Scaling::Mode::Proportional,
           "Scaling toggle must select proportional mode from pixel mode");

    engine::Scaling::toggleMode();
    expect(engine::Scaling::mode() == engine::Scaling::Mode::Pixel,
           "Scaling toggle must select pixel mode from proportional mode");
}

void physicsStoresConfigurableGravity() {
    engine::Physics::setGravity(420.0F);
    expectNear(engine::Physics::gravity(), 420.0F,
               "Physics must return the gravity configured by the game");
}

void physicsAppliesGravityOnlyToOptedInEntities() {
    engine::Physics::setGravity(400.0F);
    auto player = entity(0.0F, 0.0F, 20.0F, 20.0F);
    auto platform = entity(0.0F, 100.0F, 100.0F, 20.0F);
    auto drone = entity(200.0F, 50.0F, 20.0F, 20.0F);
    player.affectedByGravity = true;
    platform.affectedByGravity = false;
    drone.affectedByGravity = false;
    player.velocityY = -100.0F;
    platform.velocityY = 3.0F;
    drone.velocityY = -7.0F;

    engine::Physics::step({&player, &platform, &drone}, 0.25F);

    expectNear(player.velocityY, 0.0F,
               "Gravity must update an opted-in player's vertical velocity");
    expectNear(platform.velocityY, 3.0F,
               "Gravity must not update a static platform's vertical velocity");
    expectNear(drone.velocityY, -7.0F,
               "Gravity must not update an opted-out patrol drone's vertical velocity");
}

void physicsSupportsZeroGravityAndNullEntries() {
    engine::Physics::setGravity(0.0F);
    auto player = entity(0.0F, 0.0F, 20.0F, 20.0F);
    player.affectedByGravity = true;
    player.velocityY = 12.0F;

    engine::Physics::step({nullptr, &player}, 1.0F);

    expectNear(player.velocityY, 12.0F,
               "Zero configured gravity must leave opted-in vertical velocity unchanged");
}

struct TestCase {
    const char* name;
    std::function<void()> run;
};

} // namespace

int main() {
    const std::vector<TestCase> tests{
        {"collision reports interior overlap", collisionReportsInteriorOverlap},
        {"collision treats containment as overlap", collisionTreatsContainmentAsOverlap},
        {"collision excludes touching boundaries", collisionExcludesTouchingBoundaries},
        {"collision excludes separated bounds", collisionExcludesSeparatedBounds},
        {"manifold separates ordinary overlap", manifoldSeparatesOrdinaryOverlap},
        {"manifold separates full containment", manifoldSeparatesFullContainment},
        {"manifold separates equal centers", manifoldSeparatesEqualCenters},
        {"manifold separates each side", manifoldSeparatesEachSide},
        {"pixel scaling preserves logical coordinates", pixelScalingPreservesLogicalCoordinates},
        {"proportional scaling uses reference coordinates", proportionalScalingUsesReferenceCoordinates},
        {"proportional scaling scales position and size", proportionalScalingScalesPositionAndSize},
        {"proportional scaling maps non-rectangle points", proportionalScalingMapsPointsForNonRectangleRendering},
        {"proportional scaling uses independent axes", proportionalScalingUsesIndependentAxes},
        {"scaling mode can toggle between required modes", scalingModeCanToggleBetweenRequiredModes},
        {"physics stores configurable gravity", physicsStoresConfigurableGravity},
        {"physics applies gravity only to opted-in entities", physicsAppliesGravityOnlyToOptedInEntities},
        {"physics supports zero gravity and null entries", physicsSupportsZeroGravityAndNullEntries},
    };

    int failures = 0;
    for (const TestCase& test : tests) {
        try {
            test.run();
            std::cout << "PASS: " << test.name << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "FAIL: " << test.name << "\n  " << error.what() << '\n';
        }
    }

    engine::Scaling::setMode(engine::Scaling::Mode::Pixel);
    engine::Physics::setGravity(980.0F);

    std::cout << (tests.size() - failures) << "/" << tests.size() << " tests passed\n";
    return failures == 0 ? 0 : 1;
}
