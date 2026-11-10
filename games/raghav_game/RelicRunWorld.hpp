#pragma once
#include "RelicRunState.hpp"
#include "RelicRunEvents.hpp"
#include "engine/Entity.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/object/Components.hpp"
#include <cstdint>
#include <vector>
#include <optional>

namespace raghav_game {
using engine::object::ObjectId;
inline constexpr float kWorldWidth = 3840, kWorldHeight = 1080;
inline constexpr ObjectId kLocalPlayer = 0x100000000ULL;
inline constexpr ObjectId kLevelBase = 0x200000000ULL;
inline constexpr std::uint32_t kShuttleId = 0x80000001U, kLiftId = 0x80000002U,
                               kPatrolId = 0x80000003U;
inline constexpr const char* kLevelVersion = "relic-run-m4-v1";
inline constexpr ObjectId kSwitch = kLevelBase + 500, kBridge = kLevelBase + 501;
inline constexpr std::uint32_t kSwitchNetworkId = 0x80000005U, kGateNetworkId = 0x80000004U;
// The relay unlocks the bridge only after the initial crossing.
inline constexpr engine::object::Transform kSwitchBounds{2520, 916, 56, 64};

struct SpawnPoint {};

struct DeathZone {
    ObjectId destination;
};

struct PlayerTag {};

struct Exit {};

struct Hazard {};

struct Collectible {
    bool relic = false, collected = false;
};

struct RemotePlayer {
    std::uint32_t networkId = 0;
};

// Static objects come from buildLevel; dynamic membership is captured here.
struct RunObjectState {
    ObjectId id;
    engine::object::Transform transform;
    std::optional<engine::object::Body> body;
    std::optional<engine::object::Renderable> visual;
    std::optional<engine::object::PreviousTransform> previous;
    std::optional<engine::object::NetworkIdentity> identity;
    std::optional<RemotePlayer> remote;
    std::optional<Collectible> collectible;
};

struct RunSnapshot {
    std::vector<RunObjectState> objects;
    RelicRunState progress;
    std::uint32_t owner = 0;
    ObjectId spawn = kLevelBase + 1, support = 0, nextRemote = 0x300000000ULL;
    std::uint64_t generation = 0, gateRevision = 0;
    bool grounded = true;
};

void buildLevel(engine::object::Scene& scene);
void advancePaths(engine::object::Scene& scene, std::int64_t timeUs);

class RelicRunWorld {
public:
    explicit RelicRunWorld(bool withPlayer = true, engine::time::Timeline* timeline = nullptr);

    engine::object::Scene& scene() { return scene_; }

    const engine::object::Scene& scene() const { return scene_; }

    const RelicRunState& progress() const { return progress_; }

    void assignPlayer(std::uint32_t owner);
    bool step(float dt, Controls input, std::int64_t worldTimeUs, bool networked = false);
    void applyRemote(std::uint32_t id, const engine::Entity& value, bool player);
    void retainRemotePlayers(const std::vector<std::uint32_t>& ids);
    engine::Entity player() const;
    void restart(ObjectId spawn = 0);

    bool grounded() const { return grounded_; }

    ObjectId support() const { return support_; }

    engine::event::EventManager& events() { return events_; }

    void setNetworked(bool value) { networked_ = value; }

    bool gateOpen() const { return gateRevision_ != 0; }

    std::uint64_t gateRevision() const { return gateRevision_; }

    RunSnapshot capture() const;
    void restore(const RunSnapshot& snapshot);

private:
    bool interact();
    void integrate(float dt);
    void resetAt(ObjectId spawn);
    void onCollision(const RunCollision& collision);
    void dispatchPhase();
    engine::time::Timeline fallbackTime_{engine::time::systemClock(), 1000};
    engine::event::EventManager events_;
    engine::object::Scene scene_;
    RelicRunState progress_;
    std::uint32_t owner_ = 0;
    ObjectId assignedSpawn_ = kLevelBase + 1, support_ = 0;
    bool grounded_ = true;
    bool networked_ = false, resetInStep_ = false;
    Controls controls_;
    std::uint64_t generation_ = 0, gateRevision_ = 0;
    ObjectId nextRemoteId_ = 0x300000000ULL;
};
} // namespace raghav_game
