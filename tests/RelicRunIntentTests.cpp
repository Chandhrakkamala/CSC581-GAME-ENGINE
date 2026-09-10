#include "games/raghav_game/RelicRunState.hpp"

#include <cstdlib>
#include <iostream>

namespace {

int failures = 0;

void expect(bool condition, const char* description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++failures;
    }
}

void startsWithoutRelicAndIncomplete() {
    raghav_game::RelicRunState state;

    expect(!state.hasRelic(), "a new run starts without the relic");
    expect(!state.completed(), "a new run starts incomplete");
    expect(state.jewelsCollected() == 0, "a new run starts with no jewels");
}

void lockedExitCannotCompleteRun() {
    raghav_game::RelicRunState state;

    state.tryExit();

    expect(!state.hasRelic(), "attempting a locked exit does not grant the relic");
    expect(!state.completed(), "a locked exit cannot complete the run");
}

void collectingRelicChangesOnlyRelicState() {
    raghav_game::RelicRunState state;

    state.collectRelic();

    expect(state.hasRelic(), "collecting the relic records that it was collected");
    expect(!state.completed(), "collecting the relic alone does not complete the run");
}

void collectingJewelChangesOnlyJewelCount() {
    raghav_game::RelicRunState state;

    state.collectJewel();

    expect(state.jewelsCollected() == 1, "collecting a jewel increments the jewel count");
    expect(!state.hasRelic(), "collecting a jewel does not grant the relic");
    expect(!state.completed(), "collecting a jewel does not complete the run");
}

void manyJewelsAccumulateWithoutUnlockingExit() {
    raghav_game::RelicRunState state;

    constexpr int collectedJewels = 12;
    for (int jewel = 0; jewel < collectedJewels; ++jewel) {
        state.collectJewel();
    }
    state.tryExit();

    expect(state.jewelsCollected() == collectedJewels,
           "many collected jewels accumulate without a level-specific limit");
    expect(!state.hasRelic(), "jewel collection alone never grants the relic");
    expect(!state.completed(), "even many jewels cannot unlock or complete the exit");
}

void unlockedExitCompletesRun() {
    raghav_game::RelicRunState state;
    state.collectRelic();

    state.tryExit();

    expect(state.hasRelic(), "completion keeps the collected relic state");
    expect(state.completed(), "an exit reached after collecting the relic completes the run");
}

void resetClearsProgress() {
    raghav_game::RelicRunState state;
    state.collectJewel();
    state.collectJewel();
    state.collectRelic();
    state.tryExit();

    state.reset();

    expect(state.jewelsCollected() == 0, "reset clears collected jewels");
    expect(!state.hasRelic(), "reset clears the collected relic");
    expect(!state.completed(), "reset clears completion");
}

void repeatedOperationsAreSafe() {
    raghav_game::RelicRunState state;

    state.tryExit();
    state.tryExit();
    expect(!state.completed(), "repeated locked-exit attempts remain incomplete");

    state.collectRelic();
    state.collectRelic();
    expect(state.hasRelic(), "collecting an already collected relic remains safe");

    state.tryExit();
    state.tryExit();
    expect(state.completed(), "repeated unlocked-exit attempts remain complete");

    state.reset();
    state.reset();
    expect(state.jewelsCollected() == 0 && !state.hasRelic() && !state.completed(),
           "repeated resets leave a fresh run");
}

}  // namespace

int main() {
    startsWithoutRelicAndIncomplete();
    lockedExitCannotCompleteRun();
    collectingRelicChangesOnlyRelicState();
    collectingJewelChangesOnlyJewelCount();
    manyJewelsAccumulateWithoutUnlockingExit();
    unlockedExitCompletesRun();
    resetClearsProgress();
    repeatedOperationsAreSafe();

    if (failures != 0) {
        std::cerr << failures << " Relic Run intent test(s) failed.\n";
        return EXIT_FAILURE;
    }

    std::cout << "All Relic Run intent tests passed.\n";
    return EXIT_SUCCESS;
}
