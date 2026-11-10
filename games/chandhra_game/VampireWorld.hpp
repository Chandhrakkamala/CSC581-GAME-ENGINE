#pragma once
// Vampire Survivors (Milestone 3) - game rules shared by the client, the
// headless server, the offline mode and the tests. No drawing code here, so
// the server can run without a window or SDL_image.
//
// The world is an engine::object::Scene (the team's property-centric object
// model). Every object is an ID plus components. The engine provides
// Transform, Body, Renderable, Collider, NetworkIdentity, MovementPath,
// PreviousTransform and Camera; the components below are this game's own,
// added without changing the engine.
//
// Level (3840 x 1080 world, 1920 x 1080 view, the camera scrolls sideways):
//   4 hidden spawn points at the left, one per player
//   3 static platforms: a tombstone, a crypt wall, a mausoleum
//   2 hidden death zones, each surrounded by grass: the pit in the middle and
//     an open grave on the start side; clear them with a running hop (hold a
//     direction + Space) or fall in
//   2 moving obstacles: a sliding block (horizontal; solid, blocks and pushes)
//     and a spinning stick on a post (circular; hop over it or be sent back)
//   2 hidden side-scrolling boundaries at the edges of each player's view
#include "engine/net/Message.hpp"
#include "engine/net/Protocol.hpp"
#include "engine/object/Components.hpp"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace vampire {

using engine::object::ObjectId;
using engine::object::Scene;
using engine::object::Transform;

// ---------------------------------------------------------------- tuning

inline constexpr float kWorldWidth = 3840.0f;
inline constexpr float kWorldHeight = 1080.0f;
inline constexpr float kViewWidth = 1920.0f;
inline constexpr float kViewHeight = 1080.0f;
inline constexpr float kWorldMargin = 24.0f;    // the graveyard fence
inline constexpr float kMoveSpeed = 380.0f;
inline constexpr float kHopSpeed = 1000.0f;     // upward speed when a hop starts
inline constexpr float kHopGravity = 1900.0f;    // ~1.05 s in the air: a running hop covers ~400 px
inline constexpr float kBatSpeed = 190.0f;
inline constexpr float kSurvivorSize = 64.0f;
inline constexpr double kSpawnGraceSeconds = 1.5;  // bats ignore a survivor who just respawned
inline constexpr const char* kLevelVersion = "vampire-m3-v1";

// ---------------------------------------------------------------- object IDs
// Object ID = network ID wherever an object is replicated, so a snapshot
// record maps straight onto an object. Ranges never overlap:
//   1 ..                 players (assigned by the server)
//   0x80000001 ..        server-owned movers and bats (replicated)
//   0x1'0000'0000        this client's own survivor
//   0x2'0000'0000 ..     level objects, built identically on every endpoint
//   0x3'0000'0000 ..     local objects for remote players (never reused)
inline constexpr uint32_t kSliderId = 0x80000001u;   // moving obstacle, horizontal
inline constexpr uint32_t kStickId = 0x80000003u;    // spinning stick, circular
inline constexpr uint32_t kBatIdBase = 0x80000100u;
inline constexpr ObjectId kLocalPlayer = 0x100000000ull;
inline constexpr ObjectId kLevelBase = 0x200000000ull;
inline constexpr ObjectId kRemoteBase = 0x300000000ull;
inline constexpr ObjectId kStartSpawnBase = kLevelBase + 1;  // + 0..3
inline constexpr ObjectId kPitZone = kLevelBase + 20;
inline constexpr Transform kPitArea{1770, 390, 300, 300};  // a running hop clears it
inline constexpr ObjectId kGraveZone = kLevelBase + 21;
inline constexpr Transform kGraveArea{1100, 820, 220, 160};  // the open grave, start side
inline constexpr int kStartSpawnCount = 4;
inline constexpr ObjectId kLeftBoundary = kLevelBase + 40;   // hidden side-scrolling boundaries
inline constexpr ObjectId kRightBoundary = kLevelBase + 41;
inline constexpr float kScrollMargin = 0.30f;  // each boundary covers 30% of the view at its side

// ---------------------------------------------------------------- game components

// A hidden marker where a survivor (re)appears.
struct SpawnPoint { int index = 0; };
// A hidden trigger: a survivor whose feet touch it while not hopping is
// teleported to `destination`. 0 = that survivor's own start spawn.
struct DeathZone { ObjectId destination = 0; };
// A solid obstacle that moves on a path; it pushes survivors out of its way.
struct MovingObstacle {};
// Decoration drawn under everything else (the pit).
struct Ground {};
// A hidden side-scrolling boundary (-1 = left, +1 = right). It covers the
// outer 30% of the view on its side and travels with the camera. When the
// survivor collides with it, the camera translates sideways by how far the
// survivor pushed in, so the level scrolls: objects ahead come into view and
// objects behind leave it. Each client has its own pair (they are not
// replicated), so every player scrolls independently over the same world.
struct ScrollBoundary { int side = 0; };
// Surface pattern drawn over a platform's colour (its "texture"). Data only:
// the client decides how each pattern looks.
enum class Pattern { Plain, Tombstone, Brick, Blocks, Planks, Tiles };
struct Texture { Pattern pattern = Pattern::Plain; };
// A bar fixed at one end to a pivot, turning a full circle every period; its
// tip moves on a circle (the engine's MovementPath only moves along a line,
// and its collision only knows axis-aligned boxes, so this is the game's own).
struct SpinningStick {
    float pivotX = 0, pivotY = 0, length = 0, thickness = 0;
    int64_t periodUs = 1'000'000;
    float angle = 0;  // radians, set from the timeline (or the snapshot)
    SDL_FPoint tip() const;
    Transform bounds() const;              // the box around the bar (camera, replication)
    float angleAt(int64_t timeUs) const;
    bool hits(const Transform& survivor) const;  // bar overlaps the survivor's body
};
// Which sprite sheet draws this object; the client maps it to a texture.
enum class SpriteSheet { Survivor, Bat, Guide };
struct SpriteVisual { SpriteSheet sheet = SpriteSheet::Survivor; float seed = 0.0f; };
// Survivor state that is not position or velocity.
struct Survivor {
    float facingX = 0.0f, facingY = -1.0f;
    float hop = 0.0f, hopSpeed = 0.0f;  // hop height above the ground and its speed
    bool paused = false;
    double graceSeconds = 0.0;          // remaining spawn protection
    double survivalSeconds = 0.0;       // filled in by the client from its timer
    double speed = 1.0;
    uint32_t deaths = 0;
    bool airborne() const { return hop > 0.0f; }
};
struct LocalPlayer { ObjectId spawn = kStartSpawnBase; };
struct RemotePlayer { uint32_t networkId = 0; };
// A shared enemy. Simulated only by the authority (server, or offline client).
// owner is only used by bats that chase one player; the level's bats (owner 0)
// chase any player who is moving.
struct Bat { float homeX = 0, homeY = 0; uint32_t target = 0; uint32_t owner = 0; };
inline constexpr SDL_Color kBatColor{72, 22, 84, 255};
inline constexpr SDL_Color kGuideColor{8, 8, 14, 255};
// The night director's guide: a character who appears next to a player who has
// stood still and asks them to move. It is harmless and has no collider.
struct Guide { uint32_t owner = 0; };

// ---------------------------------------------------------------- player status
// Carried in EntityState::extra (the engine does not interpret it), e.g.
// "fx=1 fy=0 hop=12.5 paused=0 grace=0 time=23.4 speed=2 deaths=1".
struct PlayerStatus {
    float facingX = 0.0f, facingY = -1.0f, hop = 0.0f;
    bool paused = false, grace = false;
    double survivalSeconds = 0.0, speed = 1.0;
    uint32_t deaths = 0;
};
std::string encodeStatus(const PlayerStatus& status);
PlayerStatus decodeStatus(const std::string& extra);

// ---------------------------------------------------------------- level

// Builds the level into `scene`: static platforms, the pit (decoration plus
// hidden death zone), hidden spawn points, the sliding block and the spinning stick.
void buildGraveyard(Scene& scene);
// The sliding block as the engine's server-owned platform path, read from
// the scene so client and server cannot disagree.
std::vector<engine::net::PlatformPath> linearPlatformPaths(const Scene& scene);
SDL_Color playerColor(uint32_t networkId);
ObjectId startSpawnFor(uint32_t networkId);

// ---------------------------------------------------------------- the world

struct Controls { float moveX = 0.0f, moveY = 0.0f; bool hop = false; };
enum class Event { None, FellIn, Caught, Hit };

class VampireWorld {
public:
    // authority = simulates movers and bats itself (server or offline).
    // withLocalPlayer = has a survivor controlled by this endpoint.
    VampireWorld(bool authority, bool withLocalPlayer);

    Scene& scene() { return scene_; }
    const Scene& scene() const { return scene_; }

    // Sets this endpoint's network ID: colour and start spawn. Respawns there.
    void assignPlayer(uint32_t networkId);
    uint32_t networkId() const { return networkId_; }

    // Shared objects. The authority calls this once per tick: moves every
    // platform from the timeline, then the bats toward eligible players.
    void simulateShared(float dt, int64_t timeUs, const std::vector<engine::net::EntityState>& players);
    // Spinning stick and bats as network records (the sliding block is
    // published by the engine from linearPlatformPaths()).
    std::vector<engine::net::EntityState> sharedStates() const;

    // One frame of the local survivor. Returns what happened to it.
    // With setJudgesDeaths(false) (Milestone 4) step() only MOVES the survivor:
    // deaths are decided elsewhere (the server, or GameRules offline) and
    // arrive as events, so step() never returns anything but Event::None.
    Event step(float dt, const Controls& input, bool paused);
    void setJudgesDeaths(bool judges) { judgesDeaths_ = judges; }
    bool judgesDeaths() const { return judgesDeaths_; }
    void respawn(ObjectId spawn = 0);
    // Teleports the local survivor (a SpawnEvent told us where), clears the
    // hop and starts the spawn protection.
    void respawnAt(float x, float y);
    void countDeath() { scene_.get<Survivor>(kLocalPlayer).deaths += 1; }

    // Shared bats (authority only). `id` must be in the bat ID range.
    // Returns false when the ID is out of range or taken.
    bool addBat(uint32_t id, float x, float y, float seed, uint32_t owner = 0, SDL_Color color = kBatColor);
    // A guide for `owner`, standing at (x, y).
    bool addGuide(uint32_t id, float x, float y, float seed, uint32_t owner);
    // Removes a bat or a guide. False if there is no such object.
    bool removeBat(uint32_t id);
    // Players the level's own bats leave alone (they are standing still).
    void setCalmPlayers(std::set<uint32_t> players) { calm_ = std::move(players); }
    std::size_t batCount() const { return scene_.view<Bat>().size(); }
    // Local object for a remote player's network ID (created on first use).
    ObjectId ensureRemotePlayer(uint32_t networkId);
    std::vector<uint32_t> remoteNetworkIds() const;
    void removeRemotePlayer(uint32_t networkId);

    // Copies a network snapshot into the scene: movers and bats by ID, remote
    // players onto local objects; players missing from it are removed.
    void applySnapshot(const std::vector<engine::net::EntityState>& states);

    // The local survivor as a network record (status in `extra`).
    engine::net::EntityState localState(double survivalSeconds, double speed) const;

    // Side-scrolling: moves the camera (a component on the local survivor)
    // if the survivor collides with a hidden boundary, then re-places the
    // boundaries at the camera. Call once per frame after step().
    void updateScroll();
    const engine::object::Camera& camera() const { return scene_.get<engine::object::Camera>(kLocalPlayer); }

    // Queries used by rendering and tests.
    std::optional<ObjectId> deathZoneAt(const Transform& survivor) const;
    std::size_t remotePlayerCount() const;

private:
    void pushByObstacles();
    void moveAndBlock(Transform& t, float dx, float dy);
    void updateBats(float dt, const std::vector<engine::net::EntityState>& players);
    void advanceMovers(int64_t timeUs);

    Scene scene_;
    bool judgesDeaths_ = true;
    bool authority_ = false;
    uint32_t networkId_ = 0;
    std::set<uint32_t> calm_;
    ObjectId nextRemote_ = kRemoteBase;
};

// Feet of a survivor: the bottom strip of its box, used for death zones.
Transform feetOf(const Transform& survivor);

} // namespace vampire
