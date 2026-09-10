#pragma once

namespace raghav_game {

// Game rules kept separate from SDL so they can be exercised independently.
class RelicRunState {
public:
    void reset();
    void collectRelic();
    void collectJewel();
    void tryExit();

    bool hasRelic() const;
    int jewelsCollected() const;
    bool completed() const;

private:
    bool hasRelic_ = false;
    bool completed_ = false;
    int jewelsCollected_ = 0;
};

} // namespace raghav_game
