// Milestone 5, Section 2: chord and sequence detection tests.
#include "engine/Input.hpp"
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/input/InputPatterns.hpp"
#include "engine/time/Clock.hpp"
#include "engine/time/Timeline.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <string>
#include <vector>

using engine::input::ChordPolicy;
using engine::input::InputPatternSystem;
using engine::input::PatternMatch;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { ++failures; std::cerr << "FAIL: " << what << '\n'; }
}

std::vector<std::string> actions(InputPatternSystem& s) {
    std::vector<std::string> out;
    for (const auto& m : s.takeMatches()) out.push_back(m.action);
    return out;
}
using List = std::vector<std::string>;

constexpr auto W = SDL_SCANCODE_W, A = SDL_SCANCODE_A, D = SDL_SCANCODE_D, SPACE = SDL_SCANCODE_SPACE;
constexpr std::int64_t ms = 1000;

InputPatternSystem deferSetup() {
    InputPatternSystem s;
    s.bindTap(W, "up");
    s.bindTap(A, "left");
    s.bindTap(D, "right");
    s.bindTap(SPACE, "fire");
    s.bindChord({{W, A, D}, "super_dash", 150 * ms, ChordPolicy::Defer});
    s.bindChord({{W, SPACE}, "turbo_fire", 150 * ms, ChordPolicy::Defer});
    return s;
}

void chordPreemptsComponents() {
    auto s = deferSetup();
    s.keyDown(W, 0);
    s.keyDown(A, 40 * ms);
    check(actions(s).empty(), "component taps held back while the chord may complete");
    s.keyDown(D, 90 * ms);
    check(actions(s) == List{"super_dash"}, "three-key chord fires once, alone");
    s.advance(1000 * ms);
    check(actions(s).empty(), "cancelled taps never fire later");
    s.keyUp(W, 1100 * ms); s.keyUp(A, 1100 * ms); s.keyUp(D, 1100 * ms);
    check(actions(s).empty(), "releasing consumed keys fires nothing");
}

void tooSlowFallsBackToTaps() {
    auto s = deferSetup();
    s.keyDown(W, 0);
    s.advance(149 * ms);
    check(actions(s).empty(), "still inside the window");
    s.advance(150 * ms);
    check(actions(s) == List{"up"}, "tap fires when the window runs out");
    s.keyDown(A, 200 * ms);
    s.keyDown(D, 250 * ms);
    s.advance(500 * ms);
    check(actions(s) == List{"left", "right"}, "late keys are plain taps, no chord");
}

void releaseFiresEarly() {
    auto s = deferSetup();
    s.keyDown(SPACE, 0);
    s.keyUp(SPACE, 30 * ms);
    check(actions(s) == List{"fire"}, "quick tap fires on release, not after the window");
}

void longestChordWins() {
    auto s = deferSetup();
    s.bindChord({{W, D}, "dash", 150 * ms, ChordPolicy::Defer});
    s.keyDown(W, 0);
    s.keyDown(A, 10 * ms);
    s.keyDown(D, 20 * ms);
    check(actions(s) == List{"super_dash"}, "3-key chord beats its 2-key subset");
    s.keyUp(A, 50 * ms);
    s.keyUp(W, 50 * ms); s.keyUp(D, 50 * ms);
    s.keyDown(W, 100 * ms);
    s.keyDown(D, 120 * ms);
    check(actions(s).empty(), "2-key chord waits while the 3-key chord is still possible");
    s.advance(250 * ms);
    check(actions(s).empty(), "still possible exactly at the deadline (100 + 150 ms)");
    s.advance(251 * ms);
    check(actions(s) == List{"dash"}, "2-key chord fires once the longer one is impossible");
    s.advance(1000 * ms);
    check(actions(s).empty(), "and only once");
}

// The review case: the 2-key chord completes before the third key arrives.
// Every order of W, A, D must give super_dash and nothing else.
void longestChordWinsInEveryOrder() {
    for (const auto policy : {ChordPolicy::Defer, ChordPolicy::Overlay}) {
        std::array<SDL_Scancode, 3> order{A, D, W};   // sorted, for next_permutation
        do {
            InputPatternSystem s;
            s.bindChord({{W, D}, "dash", 150 * ms, policy});
            s.bindChord({{W, A, D}, "super_dash", 150 * ms, policy});
            s.keyDown(order[0], 0);
            s.keyDown(order[1], 20 * ms);
            s.keyDown(order[2], 40 * ms);
            s.advance(1000 * ms);
            std::string name;
            for (auto k : order) name += SDL_GetScancodeName(k);
            check(actions(s) == List{"super_dash"},
                  std::string(policy == ChordPolicy::Defer ? "defer " : "overlay ") + name + ": super_dash only");
        } while (std::next_permutation(order.begin(), order.end()));
    }
}

void shorterChordWaitEndsEarly() {
    InputPatternSystem s;
    s.bindTap(A, "left");
    s.bindChord({{W, D}, "dash", 150 * ms});
    s.bindChord({{W, A, D}, "super_dash", 150 * ms});

    // Releasing a key ends the wait: dash fires at the release.
    s.keyDown(W, 0);
    s.keyDown(D, 20 * ms);
    check(s.pendingChords() == 1, "dash waiting");
    s.keyUp(D, 60 * ms);
    auto m = s.takeMatches();
    check(m.size() == 1 && m[0].action == "dash" && m[0].timeUs == 60 * ms, "release fires the waiting chord");
    s.keyUp(W, 70 * ms);

    // Third key too late: dash fires at the deadline, then A is just a tap.
    s.keyDown(W, 1000 * ms);
    s.keyDown(D, 1020 * ms);
    s.keyDown(A, 1200 * ms);   // 200 ms after W: outside super_dash's window
    s.advance(1500 * ms);
    m = s.takeMatches();
    check(m.size() == 2 && m[0].action == "dash" && m[0].timeUs == 1150 * ms && m[1].action == "left",
          "late third key: dash at the deadline, then A's own action");
    s.keyUp(W, 1600 * ms); s.keyUp(D, 1600 * ms); s.keyUp(A, 1600 * ms);

    // No longer chord bound around it: no waiting at all.
    InputPatternSystem plain;
    plain.bindChord({{W, D}, "dash", 150 * ms});
    plain.keyDown(W, 0);
    plain.keyDown(D, 20 * ms);
    check(actions(plain) == List{"dash"} && plain.pendingChords() == 0, "no wait without a longer chord");
}

void twoChordsShareKeys() {
    auto s = deferSetup();
    s.keyDown(SPACE, 0);
    s.keyDown(W, 30 * ms);
    check(actions(s) == List{"turbo_fire"}, "W + SPACE");
    s.keyDown(A, 60 * ms);
    s.keyDown(D, 70 * ms);
    s.advance(400 * ms);
    // W is consumed by turbo_fire until released, so no super_dash.
    check(actions(s) == List{"left", "right"}, "consumed key cannot start a second chord");
}

void overlayPassesThrough() {
    InputPatternSystem s;
    s.bindTap(A, "left");
    s.bindTap(D, "right");
    s.bindChord({{A, D}, "brace", 100 * ms, ChordPolicy::Overlay});
    s.keyDown(A, 0);
    check(actions(s) == List{"left"}, "overlay: tap is immediate");
    s.keyDown(D, 50 * ms);
    check(actions(s) == List{"right", "brace"}, "overlay: tap and chord both fire");
}

void keyRepeatIgnored() {
    auto s = deferSetup();
    s.keyDown(W, 0);
    s.keyDown(W, 50 * ms);   // OS key repeat
    s.keyDown(W, 100 * ms);
    s.advance(300 * ms);
    check(actions(s) == List{"up"}, "held key is one press");
}

void sequences() {
    InputPatternSystem s;
    s.bindTap(D, "right");
    s.bindSequence({{D, D}, "dash_right", 250 * ms});
    s.keyDown(D, 0); s.keyUp(D, 50 * ms);
    s.keyDown(D, 200 * ms);
    check(actions(s) == List{"right", "right", "dash_right"}, "double tap D");
    s.keyUp(D, 250 * ms);
    s.keyDown(D, 300 * ms);
    check(actions(s) == List{"right"}, "third tap starts a new sequence");
    s.keyUp(D, 310 * ms);
    s.keyDown(D, 900 * ms);
    check(actions(s) == List{"right"}, "too slow: no double tap");

    // Longest first, whatever the binding order (review bug 2).
    InputPatternSystem order;
    order.bindSequence({{D, D}, "dash_right", 250 * ms});
    order.bindSequence({{A, D, D}, "special", 250 * ms});
    order.keyDown(A, 0);         order.keyUp(A, 10 * ms);
    order.keyDown(D, 100 * ms);  order.keyUp(D, 110 * ms);
    order.keyDown(D, 200 * ms);  order.keyUp(D, 210 * ms);
    check(actions(order) == List{"special"}, "A, D, D beats D, D bound first");
    order.keyDown(D, 1000 * ms); order.keyUp(D, 1010 * ms);
    order.keyDown(D, 1100 * ms);
    check(actions(order) == List{"dash_right"}, "D, D on its own still works");

    InputPatternSystem konami;
    const SDL_Scancode code[] = {SDL_SCANCODE_UP, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_DOWN};
    konami.bindSequence({{code, code + 4}, "cheat", 400 * ms});
    std::int64_t t = 0;
    konami.keyDown(SDL_SCANCODE_LEFT, t);   // noise before the pattern
    konami.keyUp(SDL_SCANCODE_LEFT, t += 10 * ms);
    for (auto k : code) { konami.keyDown(k, t += 100 * ms); konami.keyUp(k, t += 10 * ms); }
    check(actions(konami) == List{"cheat"}, "pattern found at the end of the history");
}

SDL_Event keyEvent(SDL_EventType type, SDL_Scancode code, std::uint64_t timestampNs) {
    SDL_Event e{};
    e.type = type;
    e.key.type = type;
    e.key.scancode = code;
    e.key.timestamp = timestampNs;
    return e;
}

// Full path: SDL-style keyboard snapshots -> Input -> patterns -> InputEventSystem -> EventManager.
void raisesInputEvents() {
    engine::time::ManualClock clock;
    engine::time::Timeline timeline(clock, 1000);   // microseconds
    engine::event::EventManager events(timeline);
    engine::event::InputEventSystem inputs(7);
    std::vector<std::string> seen;
    events.subscribe<engine::event::InputEvent>([&](const engine::event::InputEvent& e) {
        check(e.playerId == 7 && e.value == 1.0f, "event payload");
        seen.push_back(e.action);
    });
    auto s = deferSetup();
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    engine::Input::reset();
    auto frame = [&](std::int64_t us) {
        clock.set(us * 1000);
        engine::Input::update(keys.data(), static_cast<int>(keys.size()));
        s.update(inputs, events, timeline.getTime());
        events.dispatchDue();
    };
    frame(0);
    keys[W] = true; frame(16 * ms);
    keys[A] = true; frame(33 * ms);
    keys[D] = true; frame(50 * ms);
    check(seen == List{"super_dash"}, "chord raised as InputEvent through the event queue");
    keys[W] = keys[A] = keys[D] = false; frame(66 * ms);
    keys[SPACE] = true; frame(83 * ms);
    frame(300 * ms);
    check(seen == List{"super_dash", "fire"}, "deferred tap raised after its window");
}

// Two presses inside one frame keep their real order (needs SDL events).
void sameFrameOrder() {
    InputPatternSystem s;
    s.bindSequence({{A, D}, "a_then_d", 250 * ms});
    s.bindSequence({{D, A}, "d_then_a", 250 * ms});
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    engine::Input::reset();
    engine::Input::update(keys.data(), static_cast<int>(keys.size()));
    // D has the larger scancode... but here D is pressed first.
    engine::Input::processEvent(keyEvent(SDL_EVENT_KEY_DOWN, D, 1000));
    engine::Input::processEvent(keyEvent(SDL_EVENT_KEY_DOWN, A, 2000));
    keys[A] = keys[D] = true;
    engine::Input::update(keys.data(), static_cast<int>(keys.size()));
    const auto& edges = engine::Input::edges();
    check(edges.size() == 2 && edges[0].key == D && edges[1].key == A, "Input keeps arrival order");
    s.processEdges(edges, 0, 16 * ms);
    check(actions(s) == List{"d_then_a"}, "sequence sees D before A within one frame");
    check(engine::Input::isKeyJustPressed(A) && engine::Input::isKeyJustPressed(D), "old queries unchanged");
}

void timestampsBecomeGameTime() {
    InputPatternSystem s;
    s.bindSequence({{D, D}, "double", 30 * ms});
    // Frame at real 100 ms = game 1'000 ms. Presses 40 ms and 15 ms before it.
    std::vector<engine::Input::KeyEdge> edges{
        {D, true, 60'000'000}, {D, false, 70'000'000}, {D, true, 85'000'000}};
    s.processEdges(edges, 100'000'000, 1000 * ms);
    check(actions(s) == List{"double"}, "25 ms apart at 1x: within 30 ms");
    s.reset();
    s.processEdges(edges, 100'000'000, 1000 * ms, 2.0);
    check(actions(s).empty(), "same presses at 2x game speed are 50 ms apart");
    // Without timestamps every edge is 'now': same frame, zero gap.
    s.reset();
    for (auto& e : edges) e.timestampNs = 0;
    s.processEdges(edges, 0, 1000 * ms, 2.0);
    check(actions(s) == List{"double"}, "snapshot backend: frame time");
}

void sequenceTotalLimit() {
    InputPatternSystem s;
    s.bindSequence({{W, W, D}, "combo", 200 * ms, 300 * ms});
    s.keyDown(W, 0);        s.keyUp(W, 10 * ms);
    s.keyDown(W, 180 * ms); s.keyUp(W, 190 * ms);
    s.keyDown(D, 360 * ms);
    check(actions(s).empty(), "each gap fine, total 360 ms too long");
    s.keyUp(D, 370 * ms);
    s.keyDown(W, 400 * ms); s.keyUp(W, 410 * ms);
    s.keyDown(W, 500 * ms); s.keyUp(W, 510 * ms);
    s.keyDown(D, 600 * ms);
    check(actions(s) == List{"combo"}, "inside both limits");
    s.keyUp(D, 610 * ms);
    s.keyDown(W, 700 * ms); s.keyDown(A, 710 * ms); s.keyDown(W, 720 * ms);
    s.keyUp(W, 705 * ms);
    check(actions(s).empty(), "another key in between breaks the sequence");
}

void triggerVersusSet() {
    engine::time::ManualClock clock;
    engine::time::Timeline timeline(clock, 1000);
    engine::event::EventManager events(timeline);
    engine::event::InputEventSystem inputs(1);
    int count = 0;
    events.subscribe<engine::event::InputEvent>([&](const engine::event::InputEvent&) { ++count; });
    check(inputs.set(events, "dash", 1.0f), "set raises the first time");
    check(!inputs.set(events, "dash", 1.0f), "set swallows an unchanged value");
    inputs.trigger(events, "dash");
    inputs.trigger(events, "dash");
    check(!inputs.set(events, "dash", 1.0f), "trigger does not disturb set's memory");
    events.dispatchDue();
    check(count == 3, "one set + two triggers delivered");
}
} // namespace

int main() {
    chordPreemptsComponents();
    tooSlowFallsBackToTaps();
    releaseFiresEarly();
    longestChordWins();
    longestChordWinsInEveryOrder();
    shorterChordWaitEndsEarly();
    twoChordsShareKeys();
    overlayPassesThrough();
    keyRepeatIgnored();
    sequences();
    raisesInputEvents();
    sameFrameOrder();
    timestampsBecomeGameTime();
    sequenceTotalLimit();
    triggerVersusSet();
    if (failures) {
        std::cerr << failures << " input pattern test(s) failed\n";
        return 1;
    }
    std::cout << "input pattern tests passed\n";
    return 0;
}
