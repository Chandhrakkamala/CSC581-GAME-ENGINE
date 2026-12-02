// Snake prototype (Milestone 5, Section 4): rules driven through InputEvents
// and step(), the same path the game client uses.
#include "SnakeBoard.hpp"

#include "engine/event/CoreEvents.hpp"
#include "engine/input/InputPatterns.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace snake;
using engine::event::InputEvent;

namespace {

void require(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
}

SnakeConfig cfg() {
    SnakeConfig c;
    c.width = 12;
    c.height = 8;
    c.startLength = 3;
    c.secondsPerMove = 0.1f;
    c.fastestSecondsPerMove = 0.1f;  // constant speed keeps move counts exact
    return c;
}

void turn(SnakeBoard& b, const std::string& action) { b.events().raise(InputEvent{1, action, 1.0f}); }
void moves(SnakeBoard& b, int n) { for (int i = 0; i < n; ++i) b.step(0.1f); }

void movesOneCellPerTick() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    const int x = b.headX();
    moves(b, 3);
    require(b.headX() == x + 3 && b.length() == 3, "three ticks, three cells right, same length");
}

void turnsButNeverReverses() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    const int x = b.headX(), y = b.headY();
    turn(b, "left");  // straight back into the body: ignored
    moves(b, 1);
    require(b.headX() == x + 1, "reversing is ignored");
    turn(b, "down");
    moves(b, 1);
    require(b.headX() == x + 1 && b.headY() == y + 1, "a turn takes effect on the next move");
}

void eatingGrowsScoresAndRespawnsFood() {
    SnakeBoard b(cfg());
    b.placeFood(b.headX() + 1, b.headY());
    moves(b, 1);
    require(b.score() == 1, "food scores");
    moves(b, 1);
    require(b.length() == 4, "the snake grows by one on the following move");
    require(!b.occupied(b.foodX(), b.foodY()), "new food appears on a free cell");
}

void hittingAWallEndsTheGame() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    moves(b, 20);
    require(b.status() == Status::Lost, "running off the right edge is fatal");
}

void hittingYourselfEndsTheGame() {
    SnakeConfig c = cfg();
    c.startLength = 5;
    SnakeBoard b(c);
    b.placeFood(0, 0);
    turn(b, "down"); moves(b, 1);
    turn(b, "left"); moves(b, 1);
    turn(b, "up"); moves(b, 1);  // into the body
    require(b.status() == Status::Lost, "a five-long snake turning in a tight square bites itself");
}

void followingYourOwnTailIsLegal() {
    SnakeConfig c = cfg();
    c.startLength = 4;
    SnakeBoard b(c);
    b.placeFood(0, 0);
    turn(b, "down"); moves(b, 1);
    turn(b, "left"); moves(b, 1);
    turn(b, "up"); moves(b, 1);  // enters the cell the tail just left
    require(b.status() == Status::Playing, "a four-long snake can circle into its own tail cell");
}

// The sequence, through the engine's pattern system as the client wires it.
void doubleTapDashesThreeCells() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    engine::input::InputPatternSystem patterns;
    patterns.bindTap(SDL_SCANCODE_RIGHT, "right");
    patterns.bindSequence({{SDL_SCANCODE_RIGHT, SDL_SCANCODE_RIGHT}, "dash_right", 220'000});
    engine::event::InputEventSystem inputs(1);
    patterns.keyDown(SDL_SCANCODE_RIGHT, 0);
    patterns.keyUp(SDL_SCANCODE_RIGHT, 50'000);
    patterns.keyDown(SDL_SCANCODE_RIGHT, 120'000);
    for (const auto& m : patterns.takeMatches()) inputs.trigger(b.events(), m.action);
    const int x = b.headX();
    b.step(0.0f);
    require(b.headX() == x + 3, "a double tap of the current direction jumps three cells at once");

    SnakeBoard slow(cfg());
    slow.placeFood(0, 0);
    patterns.reset();
    patterns.keyDown(SDL_SCANCODE_RIGHT, 1'000'000);
    patterns.keyUp(SDL_SCANCODE_RIGHT, 1'050'000);
    patterns.keyDown(SDL_SCANCODE_RIGHT, 1'500'000);
    for (const auto& m : patterns.takeMatches()) inputs.trigger(slow.events(), m.action);
    const int sx = slow.headX();
    slow.step(0.0f);
    require(slow.headX() == sx, "two taps 500 ms apart are not a dash");
}

void doubleTapBackwardsDoesNothing() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    const int x = b.headX();
    turn(b, "left");       // the two taps: reversing is refused
    turn(b, "left");
    turn(b, "dash_left");  // the sequence: must not launch the snake either way
    b.step(0.0f);
    require(b.headX() == x && b.status() == Status::Playing,
            "a double tap opposite to the heading neither reverses nor dashes");
    turn(b, "down");
    turn(b, "down");
    turn(b, "dash_down");
    b.step(0.0f);
    require(b.headY() == b.config().height / 2 + 3, "a double tap to the side turns and dashes that way");
}

void dashHasACooldown() {
    SnakeConfig c = cfg();
    c.width = 60;  // room to keep moving while the cooldown runs out
    SnakeBoard b(c);
    b.placeFood(0, 0);
    int x = b.headX();
    turn(b, "dash_right");
    b.step(0.0f);
    require(b.headX() == x + 3 && !b.dashReady(), "the first dash jumps and starts the cooldown");
    x = b.headX();
    turn(b, "dash_right");
    b.step(0.0f);
    require(b.headX() == x, "a second dash during the cooldown is ignored");
    b.step(c.dashCooldownSeconds);  // 15 ordinary moves at 0.1 s each
    require(b.dashReady(), "the cooldown ends after dashCooldownSeconds");
    x = b.headX();
    turn(b, "dash_right");
    b.step(0.0f);
    require(b.headX() == x + 3, "after the cooldown a dash works again");
}

void foodPlacementBorrowsScratchAndGivesItBack() {
    SnakeBoard b(cfg());
    b.placeFood(b.headX() + 1, b.headY());
    moves(b, 1);  // eat: a new food is placed
    const auto m = b.scratchMemory();
    require(m.peak > 0, "placing food used the stack allocator");
    require(m.live == 0, "the scratch list was released when placement finished");
    require(!b.occupied(b.foodX(), b.foodY()), "the new food is on a free cell");
}

void speedStartsCalmAndRisesGradually() {
    SnakeBoard b;  // shipped settings
    const float start = b.movesPerSecond();
    require(start > 5.0f && start < 7.0f, "the game starts at a calm pace (5 to 7 moves per second)");
    float previous = b.movesPerSecond();
    for (int food = 1; food <= 3; ++food) {
        b.placeFood(b.headX() + 1, b.headY());
        b.step(b.config().secondsPerMove);  // one move: eat
        require(b.score() == food, "the snake ate");
        const float now = b.movesPerSecond();
        require(now > previous && now < previous * 1.05f, "each food speeds up a little, not a lot");
        previous = now;
    }
    require(b.movesPerSecond() < start * 1.12f, "three foods in, the pace is still close to the start");
}

void dashStopsAtAWall() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    moves(b, 4);  // head at column 10 of 0..11
    turn(b, "dash_right");
    b.step(0.0f);
    require(b.status() == Status::Lost && b.headX() == 11, "the dash moves one cell to the last column, then the wall ends it");
}

void bodyChurnsThroughThePoolWithoutTheHeap() {
    SnakeBoard b(cfg());
    b.placeFood(0, 0);
    const auto before = b.memory();
    moves(b, 5);
    const auto after = b.memory();
    require(after.allocations - before.allocations == 5 && after.frees - before.frees == 5,
            "each move takes one segment from the pool and returns one");
    require(after.live == static_cast<std::size_t>(b.length()), "live segments equal the snake's length");
    require(after.failedAllocations == 0 && after.chunks == 1, "the fixed pool never ran out or grew");
}

} // namespace

int main() {
    const std::vector<std::pair<const char*, void (*)()>> tests{
        {"movesOneCellPerTick", movesOneCellPerTick},
        {"turnsButNeverReverses", turnsButNeverReverses},
        {"eatingGrowsScoresAndRespawnsFood", eatingGrowsScoresAndRespawnsFood},
        {"hittingAWallEndsTheGame", hittingAWallEndsTheGame},
        {"hittingYourselfEndsTheGame", hittingYourselfEndsTheGame},
        {"followingYourOwnTailIsLegal", followingYourOwnTailIsLegal},
        {"doubleTapDashesThreeCells", doubleTapDashesThreeCells},
        {"doubleTapBackwardsDoesNothing", doubleTapBackwardsDoesNothing},
        {"dashHasACooldown", dashHasACooldown},
        {"foodPlacementBorrowsScratchAndGivesItBack", foodPlacementBorrowsScratchAndGivesItBack},
        {"speedStartsCalmAndRisesGradually", speedStartsCalmAndRisesGradually},
        {"dashStopsAtAWall", dashStopsAtAWall},
        {"bodyChurnsThroughThePoolWithoutTheHeap", bodyChurnsThroughThePoolWithoutTheHeap},
    };
    int failed = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
            std::cout << "PASS " << name << '\n';
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "FAIL " << name << ": " << e.what() << '\n';
        }
    }
    return failed == 0 ? 0 : 1;
}
