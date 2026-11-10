#pragma once
#include "RelicRunWorld.hpp"
#include "RelicRunReplay.hpp"
#include "engine/Engine.hpp"
#include <optional>
#include <vector>

namespace raghav_game {
class RelicRun {
public:
    struct MovingPlatform {
        std::uint32_t id;
        engine::Entity entity;
    };

    explicit RelicRun(engine::Engine& app);
    void update(float dt);
    void render(SDL_Renderer* renderer, int width, int height) const;

    void setPlayerId(std::uint32_t id) { world_.assignPlayer(id); }

    RelicRunWorld& world() { return world_; }

    const RelicRunWorld& world() const { return world_; }

    const RelicRunWorld& displayedWorld() const {
        return replay_.playing() ? replay_.playback() : world_;
    }

    RelicRunReplay& replay() { return replay_; }

    bool replaying() const { return replay_.playing(); }

    void setNetworked() {
        networked_ = true;
        world_.setNetworked(true);
    }

    void showHiddenObjects(bool enabled) { debug_ = enabled; }

    void setRemoteStates(const std::vector<std::pair<std::uint32_t, engine::Entity>>& players,
                         const std::vector<MovingPlatform>& platforms,
                         const std::optional<engine::Entity>& patrol);

    engine::Entity player() const { return world_.player(); }

    bool takeReset() {
        const bool value = reset_;
        reset_ = false;
        return value;
    }

private:
    void renderCompletionOverlay(SDL_Renderer* renderer, int width, int height) const;
    engine::Engine& app_;
    RelicRunWorld world_;
    engine::time::Timeline replayTime_;
    RelicRunReplay replay_;
    std::uint64_t inputEvents_ = 0, contacts_ = 0, deaths_ = 0, spawns_ = 0;
    bool networked_ = false, debug_ = false, reset_ = false;
};
} // namespace raghav_game
