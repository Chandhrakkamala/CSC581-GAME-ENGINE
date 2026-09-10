#include "RelicRunState.hpp"

namespace raghav_game {

void RelicRunState::reset() {
    hasRelic_ = false;
    completed_ = false;
    jewelsCollected_ = 0;
}

void RelicRunState::collectRelic() {
    hasRelic_ = true;
}

void RelicRunState::collectJewel() {
    ++jewelsCollected_;
}

void RelicRunState::tryExit() {
    if (hasRelic_) completed_ = true;
}

bool RelicRunState::hasRelic() const {
    return hasRelic_;
}

int RelicRunState::jewelsCollected() const {
    return jewelsCollected_;
}

bool RelicRunState::completed() const {
    return completed_;
}

} // namespace raghav_game
