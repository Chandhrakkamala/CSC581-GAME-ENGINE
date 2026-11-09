#pragma once
// NEW (Milestone 4). Snapshot support for replay.
//
// A StateProvider turns some piece of game state into text lines and back.
// SceneStateProvider covers every engine component in a Scene (Transform,
// Body, Renderable, Collider, NetworkIdentity, MovementPath,
// PreviousTransform). State that lives outside the Scene (score, health, a
// game's own components) is covered by the game implementing StateProvider
// itself and registering it with ReplayController::addStateProvider.
#include "engine/object/Components.hpp"
#include "engine/object/Scene.hpp"

#include <string>
#include <vector>

namespace engine::event {

class StateProvider {
public:
    virtual ~StateProvider() = default;
    virtual std::vector<std::string> capture() = 0;
    virtual void restore(const std::vector<std::string>& lines) = 0;
};

// Limits, stated honestly:
//  * Restore sets the components found in the snapshot. A component that was
//    ADDED to a surviving object after the snapshot is not removed (Scene has
//    no per-component erase).
//  * An object destroyed after the snapshot is brought back with only these
//    engine components; a game's own components on it need a game provider.
class SceneStateProvider final : public StateProvider {
public:
    explicit SceneStateProvider(object::Scene& scene) : scene_(scene) {}
    std::vector<std::string> capture() override;
    void restore(const std::vector<std::string>& lines) override;
private:
    object::Scene& scene_;
};

} // namespace engine::event
