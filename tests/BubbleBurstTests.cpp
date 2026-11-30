// Bubble Burst (Milestone 5, Section 3). Each test drives the board through its
// public path: InputEvents (what the keyboard produces) and step(). Layouts are
// written by hand so every expectation can be checked on paper.
#include "BubbleBoard.hpp"

#include "engine/event/CoreEvents.hpp"
#include "engine/input/InputPatterns.hpp"

#include <cmath>
#include <functional>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace bubble;
using engine::event::InputEvent;

namespace {

void require(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error(why);
}

BoardConfig quiet() {
    BoardConfig c;
    c.lowerEverySeconds = 1e9f;  // no lowering unless a test asks for it
    c.rainbowEvery = 0;          // no surprise rainbows
    return c;
}

void press(Board& b, const std::string& action, float value = 1.0f) {
    b.events().raise(InputEvent{1, action, value});
}

// Points the gun at the center of (row, col).
void aimAt(Board& b, int row, int col) {
    const Point g = b.gun(), t = b.cellCenter(row, col);
    b.setAimDegrees(std::atan2(t.x - g.x, g.y - t.y) * 180.0f / 3.14159265f);
}

// Runs frames until the shot has landed and every animation has finished.
void settle(Board& b) {
    for (int i = 0; i < 3000; ++i) {
        b.step(1.0f / 120);
        if (!b.shot() && b.falling().empty() && b.sparks().empty()) return;
    }
    throw std::runtime_error("board did not settle");
}

void shoot(Board& b, Color color, int row, int col) {
    b.loadCurrent(Kind::Normal, color);
    aimAt(b, row, col);
    press(b, "fire");
    settle(b);
}

int countColor(const Board& b, Color color) {
    int n = 0;
    for (int r = 0; r < b.rows(); ++r)
        for (int c = 0; c < b.columnsIn(r); ++c)
            if (b.cell(r, c).occupied() && b.cell(r, c).kind == Kind::Normal && b.cell(r, c).color == color) ++n;
    return n;
}

int countStones(const Board& b) {
    int n = 0;
    for (int r = 0; r < b.rows(); ++r)
        for (int c = 0; c < b.columnsIn(r); ++c)
            if (b.cell(r, c).occupied() && b.cell(r, c).kind == Kind::Stone) ++n;
    return n;
}

// ---------------------------------------------------------------- handout minimums

void shippedLevelMeetsTheHandoutMinimums() {
    Board b(BoardConfig{}, levelOne());
    std::set<Color> colors;
    std::set<int> rowsUsed;
    for (int r = 0; r < b.rows(); ++r)
        for (int c = 0; c < b.columnsIn(r); ++c)
            if (b.cell(r, c).occupied()) {
                rowsUsed.insert(r);
                if (b.cell(r, c).kind == Kind::Normal) colors.insert(b.cell(r, c).color);
            }
    require(colors.size() >= 2, "at least two colors at start");
    require(rowsUsed.size() >= 2, "at least two rows at start");
    require(b.status() == Status::Playing, "the game starts in play");
}

void aimRotatesWhileHeldAndStopsAtTheLimit() {
    Board b(quiet(), {"R"});
    press(b, "aim", -1);
    for (int i = 0; i < 30; ++i) b.step(1.0f / 60);  // half a second
    require(std::abs(b.aimDegrees() - (-50.0f)) < 1.0f, "100 deg/s for 0.5 s turns 50 degrees left");
    for (int i = 0; i < 120; ++i) b.step(1.0f / 60);
    require(b.aimDegrees() == -b.config().maxAimDeg, "aim stops at the limit");
    press(b, "aim", 0);
    b.step(1.0f / 60);
    const float held = b.aimDegrees();
    b.step(0.5f);
    require(b.aimDegrees() == held, "releasing the key stops rotation");
}

void partialAimTurnsProportionallySlower() {
    Board b(quiet(), {"R"});
    press(b, "aim", 0.3f);  // what Shift + Right produces
    for (int i = 0; i < 30; ++i) b.step(1.0f / 60);
    require(std::abs(b.aimDegrees() - 15.0f) < 0.5f, "30% aim for 0.5 s turns 15 degrees, not 50");
}

void firedBubbleSticksToTheGrid() {
    Board b(quiet(), {"R........."});
    b.loadCurrent(Kind::Normal, Color::Blue);
    aimAt(b, 0, 5);
    press(b, "fire");
    b.step(1.0f / 120);
    require(b.shot().has_value(), "fire launches a shot");
    settle(b);
    require(b.bubbleCount() == 2 && countColor(b, Color::Blue) == 1, "the shot became a grid bubble");
    require(b.cell(0, 5).occupied(), "it stuck where it was aimed (against the ceiling)");
}

void onlyOneShotFliesAtATime() {
    Board b(quiet(), {"R........."});
    aimAt(b, 0, 5);
    press(b, "fire");
    b.step(1.0f / 120);
    const auto first = b.shot()->id;
    press(b, "fire");
    b.step(1.0f / 120);
    require(b.shot() && b.shot()->id == first, "a second fire while one is flying is ignored");
}

void bubblesLowerOnATimer() {
    BoardConfig c = quiet();
    c.lowerEverySeconds = 1.0f;
    Board b(c, {"RG"});
    const float before = b.cellCenter(0, 0).y;
    for (int i = 0; i < 61; ++i) b.step(1.0f / 60);
    require(b.ceilingDrops() == 1, "one lowering after one second");
    const float rowHeight = c.radius * std::sqrt(3.0f);
    require(std::abs(b.cellCenter(0, 0).y - (before + rowHeight)) < 0.01f, "every bubble moved down one row");
    require(b.cell(0, 0).occupied() && b.cell(0, 1).occupied(), "lowering keeps the bubbles");
}

void reachingTheBottomEndsTheGame() {
    BoardConfig c = quiet();
    c.rows = 4;
    c.lowerEverySeconds = 1.0f;
    Board b(c, {"R.........", "G........", "B.........", "Y........"});
    b.step(0.5f);
    require(b.status() == Status::Playing, "touching the deadline exactly is still in play");
    b.step(0.6f);
    require(b.status() == Status::Lost, "one more row down crosses the deadline");
    press(b, "fire");
    b.step(1.0f / 60);
    require(!b.shot(), "no firing after the game ends");
}

// ---------------------------------------------------------------- matching rules

void threeOfAColorPopAndClearingTheBoardWins() {
    Board b(quiet(), {"RR........"});
    shoot(b, Color::Red, 0, 2);
    require(b.bubbleCount() == 0, "the red group of three popped");
    require(b.score() == 30, "10 points per popped bubble");
    require(b.status() == Status::Won, "an empty board is a win");
}

void twoOfAColorStay() {
    Board b(quiet(), {"R........."});
    shoot(b, Color::Red, 0, 1);
    require(countColor(b, Color::Red) == 2 && b.score() == 0, "a pair does not pop");
}

void bubblesCutLooseFall() {
    // The blue bubble hangs only from the two greens.
    Board b(quiet(), {"GG........", "B........"});
    shoot(b, Color::Green, 0, 2);
    require(b.bubbleCount() == 0, "greens popped and the blue below them fell");
    require(b.score() == 30 + 20, "falling bubbles score 20");
}

void stonesNeverMatchButFallWhenCutLoose() {
    Board b(quiet(), {"YY........", "S........"});
    shoot(b, Color::Yellow, 0, 2);
    require(countStones(b) == 0, "the stone hanging from the yellows fell with them");

    Board c(quiet(), {"S.S......."});
    shoot(c, Color::Red, 0, 1);
    require(countStones(c) == 2, "a red next to stones does not match them");
}

void rainbowTakesTheColorItHits() {
    Board b(quiet(), {"BB........"});
    b.loadCurrent(Kind::Rainbow, Color::None);
    aimAt(b, 0, 2);
    press(b, "fire");
    settle(b);
    require(b.bubbleCount() == 0, "a rainbow touching blues acts as the third blue");
}

void swapExchangesCurrentAndNext() {
    Board b(quiet(), {"RGBY"});
    const auto current = b.currentColor(), next = b.nextColor();
    press(b, "swap");
    b.step(1.0f / 60);
    require(b.currentColor() == next && b.nextColor() == current, "swap exchanges the two bubbles");
}

void firingLoadsTheNextBubble() {
    Board b(quiet(), {"RGBY"});
    const auto next = b.nextColor();
    aimAt(b, 0, 7);
    press(b, "fire");
    b.step(1.0f / 120);
    require(b.currentColor() == next, "after a launch the next bubble moves into the gun");
}

// ---------------------------------------------------------------- the chord

// Runs a key timeline through the engine's pattern system the way the game
// client does, raising one InputEvent per recognized action.
void playKeys(Board& b, const std::vector<std::pair<SDL_Scancode, std::int64_t>>& downs) {
    engine::input::InputPatternSystem patterns;
    patterns.bindTap(SDL_SCANCODE_SPACE, "fire");
    patterns.bindChord({{SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT}, "bomb", 120'000,
                        engine::input::ChordPolicy::Overlay});
    engine::event::InputEventSystem inputs(1);
    for (const auto& [key, t] : downs) patterns.keyDown(key, t);
    patterns.advance(downs.back().second + 1'000'000);
    for (const auto& m : patterns.takeMatches()) inputs.trigger(b.events(), m.action);
}

void leftPlusRightFiresABombThatClearsStones() {
    BoardConfig c = quiet();
    c.bombCost = 1;
    Board b(c, {"RR.SSSS..."});

    playKeys(b, {{SDL_SCANCODE_LEFT, 0}, {SDL_SCANCODE_RIGHT, 30'000}});
    b.step(1.0f / 120);
    require(!b.shot(), "no bomb before the meter is charged");

    shoot(b, Color::Red, 0, 2);
    require(b.bombReady(), "one match charges the meter (cost 1 in this test)");

    b.setAimDegrees(0);
    playKeys(b, {{SDL_SCANCODE_LEFT, 0}, {SDL_SCANCODE_RIGHT, 30'000}});
    b.step(1.0f / 120);
    require(b.shot() && b.shot()->kind == Kind::Bomb, "Left+Right together launches a bomb");
    settle(b);
    require(countStones(b) == 0, "the blast removed the stones, which colors never can");
    require(!b.bombReady(), "the bomb used the charge");
}

void leftThenRightTooSlowlyIsNotABomb() {
    BoardConfig c = quiet();
    c.bombCost = 1;
    Board b(c, {"RR.SSSS..."});
    shoot(b, Color::Red, 0, 2);
    playKeys(b, {{SDL_SCANCODE_LEFT, 0}, {SDL_SCANCODE_RIGHT, 400'000}});
    b.step(1.0f / 120);
    require(!b.shot() && b.bombReady(), "keys pressed 400 ms apart are two separate presses");
}

// ---------------------------------------------------------------- memory

void popAnimationsUseThePoolAndGiveItBack() {
    Board b(quiet(), {"RR........", "G........"});
    shoot(b, Color::Red, 0, 2);
    const auto m = b.memory();
    require(m.falling.allocations == 4, "3 popped + 1 dropped bubble each took a pool slot");
    require(m.falling.live == 0 && m.sparks.live == 0, "finished animations returned their slots");
    require(m.falling.failedAllocations == 0 && m.falling.chunks == 1, "the pop pool was big enough and never grew");
    require(m.scratch.peak > 0 && m.scratch.live == 0, "flood fill used the stack and rolled it back");
}

void aFullSparkPoolSkipsTheEffectNotTheRule() {
    BoardConfig c = quiet();
    c.sparkCapacity = 2;
    Board b(c, {"RR........"});
    shoot(b, Color::Red, 0, 2);
    require(b.score() == 30 && b.bubbleCount() == 0, "scoring is unaffected");
    require(b.memory().sparks.failedAllocations > 0, "the refused sparks were counted");
}

void badLayoutsAreRejected() {
    bool threw = false;
    try { Board b(quiet(), {"RRRRRRRRRRR"}); } catch (const std::invalid_argument&) { threw = true; }
    require(threw, "an even row wider than 10 is rejected");
    threw = false;
    try { Board b(quiet(), {"R", "RRRRRRRRRR"}); } catch (const std::invalid_argument&) { threw = true; }
    require(threw, "an odd row wider than 9 is rejected");
    threw = false;
    try { Board b(quiet(), {"X"}); } catch (const std::invalid_argument&) { threw = true; }
    require(threw, "an unknown code is rejected");
}

} // namespace

int main() {
    const std::vector<std::pair<const char*, void (*)()>> tests{
        {"shippedLevelMeetsTheHandoutMinimums", shippedLevelMeetsTheHandoutMinimums},
        {"aimRotatesWhileHeldAndStopsAtTheLimit", aimRotatesWhileHeldAndStopsAtTheLimit},
        {"partialAimTurnsProportionallySlower", partialAimTurnsProportionallySlower},
        {"firedBubbleSticksToTheGrid", firedBubbleSticksToTheGrid},
        {"onlyOneShotFliesAtATime", onlyOneShotFliesAtATime},
        {"bubblesLowerOnATimer", bubblesLowerOnATimer},
        {"reachingTheBottomEndsTheGame", reachingTheBottomEndsTheGame},
        {"threeOfAColorPopAndClearingTheBoardWins", threeOfAColorPopAndClearingTheBoardWins},
        {"twoOfAColorStay", twoOfAColorStay},
        {"bubblesCutLooseFall", bubblesCutLooseFall},
        {"stonesNeverMatchButFallWhenCutLoose", stonesNeverMatchButFallWhenCutLoose},
        {"rainbowTakesTheColorItHits", rainbowTakesTheColorItHits},
        {"swapExchangesCurrentAndNext", swapExchangesCurrentAndNext},
        {"firingLoadsTheNextBubble", firingLoadsTheNextBubble},
        {"leftPlusRightFiresABombThatClearsStones", leftPlusRightFiresABombThatClearsStones},
        {"leftThenRightTooSlowlyIsNotABomb", leftThenRightTooSlowlyIsNotABomb},
        {"popAnimationsUseThePoolAndGiveItBack", popAnimationsUseThePoolAndGiveItBack},
        {"aFullSparkPoolSkipsTheEffectNotTheRule", aFullSparkPoolSkipsTheEffectNotTheRule},
        {"badLayoutsAreRejected", badLayoutsAreRejected},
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
