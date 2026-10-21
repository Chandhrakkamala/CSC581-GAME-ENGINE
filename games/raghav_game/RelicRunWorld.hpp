#pragma once
#include "RelicRunState.hpp"
#include "engine/Entity.hpp"
#include "engine/object/Components.hpp"
#include <cstdint>
#include <vector>

namespace raghav_game {
using engine::object::ObjectId;
inline constexpr float kWorldWidth = 3840, kWorldHeight = 1080;
inline constexpr ObjectId kLocalPlayer = 0x100000000ULL;
inline constexpr ObjectId kLevelBase = 0x200000000ULL;
inline constexpr std::uint32_t kShuttleId = 0x80000001U, kLiftId = 0x80000002U, kPatrolId = 0x80000003U;
inline constexpr const char* kLevelVersion = "relic-run-m3-v1";
struct SpawnPoint {};
struct DeathZone { ObjectId destination; };
struct PlayerTag {};
struct Exit {};
struct Hazard {};
struct Collectible { bool relic = false, collected = false; };
struct RemotePlayer { std::uint32_t networkId = 0; };
struct Controls { float horizontal = 0; bool jump = false, restart = false; };

void buildLevel(engine::object::Scene& scene);
void advancePaths(engine::object::Scene& scene, std::int64_t timeUs);

// No window, event polling, transport, or renderer ownership. The same model
// is used by the offline game, the network client, server and headless tests.
class RelicRunWorld {
public:
    explicit RelicRunWorld(bool withPlayer = true);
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
private:
    bool interact();
    void integrate(float dt);
    engine::object::Scene scene_;
    RelicRunState progress_;
    std::uint32_t owner_ = 0;
    ObjectId assignedSpawn_ = kLevelBase+1, support_ = 0;
    bool grounded_ = true;
    ObjectId nextRemoteId_ = 0x300000000ULL;
};
}
