#include "engine/event/CoreEvents.hpp"

#include "engine/event/EventManager.hpp"
#include "engine/object/Components.hpp"

#include <algorithm>

namespace engine::event {

void registerCoreEvents(EventTypeRegistry& r) {
    r.add<InputEvent>("Input", Route::ToServer, Role::Cause,
        [](FieldWriter& w, const InputEvent& e) {
            w.put("player", e.playerId).put("action", e.action).put("value", e.value);
        },
        [](const FieldReader& f) {
            const auto player = f.u64("player");
            if (player > UINT32_MAX) {
                throw std::invalid_argument("Input player id overflow");
            }
            return InputEvent{static_cast<std::uint32_t>(player), f.str("action"),
                              f.f32Or("value", 1.0f)};
        });
    // An Input event may only speak for the player who sent it.
    r.authorize<InputEvent>([](const InputEvent& e, std::uint32_t sender) { return e.playerId == sender; });
    r.add<CollisionEvent>("Collision", Route::Local, Role::Effect,
        [](FieldWriter& w, const CollisionEvent& e) { w.put("a", e.a).put("b", e.b); },
        [](const FieldReader& f) { return CollisionEvent{f.u64("a"), f.u64("b")}; });
    r.add<DeathEvent>("Death", Route::ToClients, Role::Effect,
        [](FieldWriter& w, const DeathEvent& e) {
            w.put("entity", e.entity).put("killer", e.killer).put("cause", e.cause);
        },
        [](const FieldReader& f) {
            return DeathEvent{f.u64("entity"), f.u64("killer"), f.strOr("cause", "")};
        });
    r.add<SpawnEvent>("Spawn", Route::ToClients, Role::Effect,
        [](FieldWriter& w, const SpawnEvent& e) {
            w.put("entity", e.entity).put("kind", e.kind).put("x", e.x).put("y", e.y);
        },
        [](const FieldReader& f) {
            return SpawnEvent{f.u64("entity"), f.strOr("kind", ""), f.f32Or("x", 0), f.f32Or("y", 0)};
        });

    auto control = [&](auto tag, const char* name) {
        using T = decltype(tag);
        r.add<T>(name, Route::Local, Role::Control,
                 [](FieldWriter&, const T&) {}, [](const FieldReader&) { return T{}; });
    };
    control(StartRecordingEvent{}, "StartRecording");
    control(StopRecordingEvent{}, "StopRecording");
    control(StartPlaybackEvent{}, "StartPlayback");
    control(StopPlaybackEvent{}, "StopPlayback");
    r.add<PlaybackControlEvent>("PlaybackControl", Route::Local, Role::Control,
        [](FieldWriter& w, const PlaybackControlEvent& e) { w.put("speed", e.speed).put("paused", e.paused); },
        [](const FieldReader& f) { return PlaybackControlEvent{f.f64Or("speed", 1.0), f.boolean("paused")}; });
}

std::size_t CollisionEventSystem::update(object::Scene& scene, EventManager& events) {
    const auto ids = scene.view<object::Transform, object::Collider>();
    std::set<std::pair<std::uint64_t, std::uint64_t>> now;
    std::size_t raised = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        for (std::size_t j = i + 1; j < ids.size(); ++j) {
            const auto& a = scene.get<object::Transform>(ids[i]);
            const auto& b = scene.get<object::Transform>(ids[j]);
            if (!object::overlaps(a, b)) continue;
            const auto key = std::make_pair(std::min(ids[i], ids[j]), std::max(ids[i], ids[j]));
            now.insert(key);
            if (!touching_.count(key)) {
                events.raise(CollisionEvent{key.first, key.second});
                ++raised;
            }
        }
    }
    touching_ = std::move(now);
    return raised;
}

bool InputEventSystem::set(EventManager& events, const std::string& action, float value) {
    const auto it = last_.find(action);
    if (it != last_.end() && it->second == value) return false;
    last_[action] = value;
    events.raise(InputEvent{playerId_, action, value});
    return true;
}

void InputEventSystem::trigger(EventManager& events, const std::string& action, float value) {
    events.raise(InputEvent{playerId_, action, value});
}

} // namespace engine::event
