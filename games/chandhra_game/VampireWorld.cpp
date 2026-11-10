#include "VampireWorld.hpp"

#include "engine/Collision.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

namespace vampire {

using engine::net::EntityKind;
using engine::net::EntityState;
using engine::object::Body;
using engine::object::Collider;
using engine::object::MovementPath;
using engine::object::NetworkIdentity;
using engine::object::PreviousTransform;
using engine::object::Renderable;

namespace {
constexpr double kPi = 3.14159265358979323846;

bool contains(const Transform& r, float x, float y) {
    return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

// ---- level building helpers: each object is a combination of components ----
void solid(Scene& s, ObjectId id, Transform t, SDL_Color c, Pattern p) {
    s.create(id);
    s.set(id, t);
    s.set(id, Renderable{c});
    s.set(id, Texture{p});
    s.set(id, Collider{false});
}
void ground(Scene& s, ObjectId id, Transform t, SDL_Color c) {
    s.create(id);
    s.set(id, t);
    s.set(id, Renderable{c});
    s.set(id, Ground{});
}
void spawn(Scene& s, ObjectId id, float x, float y, int index) {  // hidden: no Renderable
    s.create(id);
    s.set(id, Transform{x, y, kSurvivorSize, kSurvivorSize});
    s.set(id, SpawnPoint{index});
}
void deathZone(Scene& s, ObjectId id, Transform t, ObjectId destination) {  // hidden: no Renderable
    s.create(id);
    s.set(id, t);
    s.set(id, Collider{true});
    s.set(id, DeathZone{destination});
}
void mover(Scene& s, ObjectId id, Transform t, SDL_Color c, Pattern p) {
    solid(s, id, t, c, p);  // solid like a static platform, but on a path
    s.set(id, MovingObstacle{});
    s.set(id, PreviousTransform{t});
    s.set(id, NetworkIdentity{0});  // owned by the server
}
} // namespace

// ---------------------------------------------------------------- components

float SpinningStick::angleAt(int64_t timeUs) const {
    const int64_t period = std::max<int64_t>(1, periodUs);
    const int64_t phase = ((timeUs % period) + period) % period;
    return static_cast<float>(2.0 * kPi * static_cast<double>(phase) / static_cast<double>(period));
}

SDL_FPoint SpinningStick::tip() const {
    return SDL_FPoint{pivotX + length * std::cos(angle), pivotY + length * std::sin(angle)};
}

Transform SpinningStick::bounds() const {
    const SDL_FPoint end = tip();
    const float pad = thickness * 0.5f;
    const float x0 = std::min(pivotX, end.x) - pad, y0 = std::min(pivotY, end.y) - pad;
    return Transform{x0, y0, std::fabs(end.x - pivotX) + thickness, std::fabs(end.y - pivotY) + thickness};
}

bool SpinningStick::hits(const Transform& t) const {
    // Distance from the survivor's centre to the bar (a line segment), compared
    // with half the bar's thickness plus the survivor's body radius.
    const SDL_FPoint end = tip();
    const float cx = t.x + t.width * 0.5f, cy = t.y + t.height * 0.5f;
    const float dx = end.x - pivotX, dy = end.y - pivotY;
    const float len2 = dx * dx + dy * dy;
    const float u = len2 > 0 ? std::clamp(((cx - pivotX) * dx + (cy - pivotY) * dy) / len2, 0.0f, 1.0f) : 0.0f;
    const float px = pivotX + u * dx, py = pivotY + u * dy;
    const float bodyRadius = t.width * 0.35f;
    return std::hypot(cx - px, cy - py) < thickness * 0.5f + bodyRadius;
}

Transform feetOf(const Transform& t) {
    return Transform{t.x + 12.0f, t.y + t.height - 16.0f, t.width - 24.0f, 16.0f};
}

// ---------------------------------------------------------------- player status

std::string encodeStatus(const PlayerStatus& s) {
    char buffer[200];
    std::snprintf(buffer, sizeof buffer, "fx=%.3f fy=%.3f hop=%.1f paused=%d grace=%d time=%.3f speed=%.2f deaths=%u",
                  s.facingX, s.facingY, s.hop, s.paused ? 1 : 0, s.grace ? 1 : 0, s.survivalSeconds, s.speed,
                  s.deaths);
    return buffer;  // the engine never changes the C locale, so '.' everywhere
}

PlayerStatus decodeStatus(const std::string& extra) {
    PlayerStatus s;
    std::istringstream stream(extra);
    std::string token;
    while (stream >> token) {
        const auto eq = token.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = token.substr(0, eq);
        const char* value = token.c_str() + eq + 1;
        if (key == "fx") s.facingX = std::strtof(value, nullptr);
        else if (key == "fy") s.facingY = std::strtof(value, nullptr);
        else if (key == "hop") s.hop = std::strtof(value, nullptr);
        else if (key == "paused") s.paused = std::atoi(value) != 0;
        else if (key == "grace") s.grace = std::atoi(value) != 0;
        else if (key == "time") s.survivalSeconds = std::strtod(value, nullptr);
        else if (key == "speed") s.speed = std::strtod(value, nullptr);
        else if (key == "deaths") s.deaths = static_cast<uint32_t>(std::strtoul(value, nullptr, 10));
    }
    return s;
}

// ---------------------------------------------------------------- level

void buildGraveyard(Scene& s) {
    // Only what Part 2 asks for: 4 spawn points, 3 static platforms, 2 moving
    // obstacles (two patterns) and 2 death zones.

    // Hidden spawn points, one per player so four players never overlap.
    spawn(s, kStartSpawnBase + 0, 220, 220, 0);
    spawn(s, kStartSpawnBase + 1, 220, 796, 1);
    spawn(s, kStartSpawnBase + 2, 520, 220, 2);
    spawn(s, kStartSpawnBase + 3, 520, 796, 3);

    // The death zone: a pit in the middle of the lawn, grass on all sides.
    // Clear it with a running hop (direction + Space); fall in and you go back
    // to your own spawn.
    // The trigger is hidden; a Ground decoration of the same size shows it.
    ground(s, kLevelBase + 60, kPitArea, {18, 14, 24, 255});
    deathZone(s, kPitZone, kPitArea, 0);
    // A second death zone: an open grave on the start side. Its designated
    // spawn is a fixed one (spawn 1), to show a zone choosing its destination.
    ground(s, kLevelBase + 61, kGraveArea, {50, 34, 22, 255});
    deathZone(s, kGraveZone, kGraveArea, kStartSpawnBase + 0);

    // Static platforms: three different position/size/colour/texture combinations.
    solid(s, kLevelBase + 100, {900, 300, 64, 78}, {96, 100, 108, 255}, Pattern::Tombstone);
    solid(s, kLevelBase + 101, {2600, 700, 360, 48}, {92, 64, 44, 255}, Pattern::Brick);       // crypt wall
    solid(s, kLevelBase + 102, {3300, 300, 180, 180}, {88, 70, 112, 255}, Pattern::Blocks);    // mausoleum

    // Moving obstacles: solid blocks on paths that block and push survivors.
    // Sliding block: left <-> right on the lawn (engine MovementPath).
    mover(s, kSliderId, {1000, 600, 120, 60}, {150, 104, 60, 255}, Pattern::Planks);
    s.set(kSliderId, MovementPath{1000, 600, 1500, 600, 5'000'000});
    // Spinning stick: a bar on a post in the far half, turning a full circle
    // every 6 s (game SpinningStick). Hop over it as it comes round.
    const SpinningStick stick{2700, 420, 260, 22, 6'000'000, 0.0f};
    s.create(kStickId);
    s.set(kStickId, stick);
    s.set(kStickId, stick.bounds());
    s.set(kStickId, Renderable{{70, 62, 66, 255}});
    s.set(kStickId, NetworkIdentity{0});  // owned by the server
}

std::vector<engine::net::PlatformPath> linearPlatformPaths(const Scene& scene) {
    std::vector<engine::net::PlatformPath> paths;
    for (auto id : scene.view<MovementPath, Transform, Renderable>()) {
        const auto& m = scene.get<MovementPath>(id);
        const auto& t = scene.get<Transform>(id);
        paths.push_back({static_cast<uint32_t>(id), m.startX, m.startY, m.endX, m.endY, t.width, t.height,
                         m.periodUs, engine::net::packColor(scene.get<Renderable>(id).color)});
    }
    return paths;
}

SDL_Color playerColor(uint32_t networkId) {
    static const std::array<SDL_Color, 6> palette{{
        {158, 40, 52, 255}, {40, 110, 170, 255}, {200, 150, 40, 255},
        {60, 150, 90, 255}, {150, 70, 170, 255}, {210, 110, 60, 255},
    }};
    return palette[(networkId == 0 ? 0 : networkId - 1) % palette.size()];
}

ObjectId startSpawnFor(uint32_t networkId) {
    return kStartSpawnBase + ((networkId == 0 ? 0 : networkId - 1) % kStartSpawnCount);
}

// ---------------------------------------------------------------- the world

VampireWorld::VampireWorld(bool authority, bool withLocalPlayer) : authority_(authority) {
    buildGraveyard(scene_);
    if (withLocalPlayer) {
        scene_.create(kLocalPlayer);
        scene_.set(kLocalPlayer, Transform{0, 0, kSurvivorSize, kSurvivorSize});
        scene_.set(kLocalPlayer, Body{});
        scene_.set(kLocalPlayer, Renderable{playerColor(1)});
        scene_.set(kLocalPlayer, Collider{false});
        scene_.set(kLocalPlayer, NetworkIdentity{0});
        scene_.set(kLocalPlayer, Survivor{});
        scene_.set(kLocalPlayer, LocalPlayer{startSpawnFor(1)});
        scene_.set(kLocalPlayer, SpriteVisual{SpriteSheet::Survivor, 0.0f});
        scene_.set(kLocalPlayer, engine::object::Camera{});  // this player's view of the world
        // Hidden side-scrolling boundaries (Transform + ScrollBoundary, no Renderable).
        scene_.create(kLeftBoundary);
        scene_.set(kLeftBoundary, ScrollBoundary{-1});
        scene_.set(kLeftBoundary, Collider{true});
        scene_.create(kRightBoundary);
        scene_.set(kRightBoundary, ScrollBoundary{+1});
        scene_.set(kRightBoundary, Collider{true});
        respawn();
        updateScroll();
    }
    if (authority_) {
        // Two shared bats, one per yard. Tall boxes match the sprite's shape.
        const std::array<std::pair<SDL_FPoint, float>, 2> bats{{{{1000, 120}, 0.0f}, {{3400, 880}, 0.3f}}};
        uint32_t id = kBatIdBase + 1;
        for (const auto& [home, seed] : bats) {
            scene_.create(id);
            scene_.set(id, Transform{home.x, home.y, 72, 78});
            scene_.set(id, Body{});
            scene_.set(id, Renderable{{72, 22, 84, 255}});
            scene_.set(id, Bat{home.x, home.y, 0});
            scene_.set(id, SpriteVisual{SpriteSheet::Bat, seed});
            scene_.set(id, NetworkIdentity{0});
            ++id;
        }
    }
}

void VampireWorld::assignPlayer(uint32_t networkId) {
    if (networkId == 0 || networkId == networkId_ || !scene_.contains(kLocalPlayer)) return;
    networkId_ = networkId;
    scene_.get<LocalPlayer>(kLocalPlayer).spawn = startSpawnFor(networkId);
    scene_.get<Renderable>(kLocalPlayer).color = playerColor(networkId);
    scene_.get<NetworkIdentity>(kLocalPlayer).owner = networkId;
    respawn();
}

void VampireWorld::respawn(ObjectId spawnId) {
    const ObjectId destination = spawnId ? spawnId : scene_.get<LocalPlayer>(kLocalPlayer).spawn;
    if (!scene_.find<SpawnPoint>(destination)) throw std::invalid_argument("respawn target is not a spawn point");
    auto& t = scene_.get<Transform>(kLocalPlayer);
    const auto& at = scene_.get<Transform>(destination);
    t.x = at.x;
    t.y = at.y;
    scene_.set(kLocalPlayer, Body{});
    auto& s = scene_.get<Survivor>(kLocalPlayer);
    s.hop = s.hopSpeed = 0.0f;
    s.graceSeconds = kSpawnGraceSeconds;
}

void VampireWorld::respawnAt(float x, float y) {
    auto& t = scene_.get<Transform>(kLocalPlayer);
    t.x = x;
    t.y = y;
    scene_.set(kLocalPlayer, Body{});
    auto& s = scene_.get<Survivor>(kLocalPlayer);
    s.hop = s.hopSpeed = 0.0f;
    s.graceSeconds = kSpawnGraceSeconds;
}

bool VampireWorld::addBat(uint32_t id, float x, float y, float seed, uint32_t owner, SDL_Color color) {
    if (id < kBatIdBase || id >= kBatIdBase + 256 || scene_.contains(id)) return false;
    // A kill-cam replay restores an older snapshot (the bat is gone) and then
    // replays the Spawn that summoned it, so the ID may have been used before.
    if (scene_.wasUsed(id)) scene_.recreate(id); else scene_.create(id);
    scene_.set(id, Transform{x, y, 72, 78});
    scene_.set(id, Body{});
    scene_.set(id, Renderable{color});
    scene_.set(id, Bat{x, y, 0, owner});
    scene_.set(id, SpriteVisual{SpriteSheet::Bat, seed});
    scene_.set(id, NetworkIdentity{0});
    return true;
}

bool VampireWorld::addGuide(uint32_t id, float x, float y, float seed, uint32_t owner) {
    if (id < kBatIdBase || id >= kBatIdBase + 256 || scene_.contains(id)) return false;
    if (scene_.wasUsed(id)) scene_.recreate(id); else scene_.create(id);   // see addBat
    scene_.set(id, Transform{x, y, 64, 84});
    scene_.set(id, Renderable{kGuideColor});
    scene_.set(id, Guide{owner});
    scene_.set(id, SpriteVisual{SpriteSheet::Guide, seed});
    scene_.set(id, NetworkIdentity{0});
    return true;
}

bool VampireWorld::removeBat(uint32_t id) {
    if (!scene_.contains(id) || (!scene_.find<Bat>(id) && !scene_.find<Guide>(id))) return false;
    scene_.remove(id);
    scene_.flushRemovals();
    return true;
}

ObjectId VampireWorld::ensureRemotePlayer(uint32_t networkId) {
    for (auto id : scene_.view<RemotePlayer>())
        if (scene_.get<RemotePlayer>(id).networkId == networkId) return id;
    const ObjectId local = ++nextRemote_;  // never reuse an ID, even after a rejoin
    scene_.create(local);
    scene_.set(local, RemotePlayer{networkId});
    scene_.set(local, NetworkIdentity{networkId});
    scene_.set(local, Collider{false});
    scene_.set(local, SpriteVisual{SpriteSheet::Survivor, static_cast<float>(networkId) * 0.37f});
    scene_.set(local, Transform{});
    scene_.set(local, Body{});
    scene_.set(local, Renderable{playerColor(networkId)});
    scene_.set(local, Survivor{});
    return local;
}

std::vector<uint32_t> VampireWorld::remoteNetworkIds() const {
    std::vector<uint32_t> ids;
    for (auto id : scene_.view<RemotePlayer>()) ids.push_back(scene_.get<RemotePlayer>(id).networkId);
    return ids;
}

void VampireWorld::removeRemotePlayer(uint32_t networkId) {
    for (auto id : scene_.view<RemotePlayer>())
        if (scene_.get<RemotePlayer>(id).networkId == networkId) scene_.remove(id);
    scene_.flushRemovals();
}

// ---- side-scrolling ----

void VampireWorld::updateScroll() {
    auto& camera = scene_.get<engine::object::Camera>(kLocalPlayer);
    const auto& t = scene_.get<Transform>(kLocalPlayer);
    const float band = kViewWidth * kScrollMargin;
    auto place = [&] {  // the boundaries travel with the camera
        scene_.set(kLeftBoundary, Transform{camera.x, camera.y, band, kViewHeight});
        scene_.set(kRightBoundary, Transform{camera.x + kViewWidth - band, camera.y, band, kViewHeight});
    };
    place();
    // Collision with a boundary (or having passed it, e.g. after a respawn
    // teleport) translates the view sideways by exactly that much.
    const auto& left = scene_.get<Transform>(kLeftBoundary);
    const auto& right = scene_.get<Transform>(kRightBoundary);
    if (t.x + t.width > right.x) camera.x += (t.x + t.width) - right.x;
    else if (t.x < left.x + left.width) camera.x -= (left.x + left.width) - t.x;
    camera.x = std::clamp(camera.x, 0.0f, kWorldWidth - kViewWidth);  // stop at the ends of the world
    camera.y = 0.0f;                                                   // the world is one screen tall
    place();
}

// ---- shared objects (authority only) ----

void VampireWorld::advanceMovers(int64_t timeUs) {
    for (auto id : scene_.view<MovementPath, Transform>()) {
        auto& t = scene_.get<Transform>(id);
        const auto& m = scene_.get<MovementPath>(id);
        const Transform next = m.at(timeUs, t.width, t.height);
        const int64_t period = std::max<int64_t>(2, m.periodUs);
        const float sign = (((timeUs % period) + period) % period) < period / 2 ? 1.0f : -1.0f;
        scene_.set(id, Body{sign * (m.endX - m.startX) * 2'000'000.0f / period,
                            sign * (m.endY - m.startY) * 2'000'000.0f / period, false});
        t = next;
    }
    for (auto id : scene_.view<SpinningStick, Transform>()) {
        auto& stick = scene_.get<SpinningStick>(id);
        stick.angle = stick.angleAt(timeUs);
        scene_.get<Transform>(id) = stick.bounds();
    }
}

void VampireWorld::updateBats(float dt, const std::vector<EntityState>& players) {
    for (auto id : scene_.view<Bat, Transform, Body>()) {
        auto& bat = scene_.get<Bat>(id);
        auto& t = scene_.get<Transform>(id);
        auto& body = scene_.get<Body>(id);
        const float cx = t.x + t.width * 0.5f, cy = t.y + t.height * 0.5f;

        // Nearest player who is neither paused nor protected after a respawn.
        bat.target = 0;
        float best = std::numeric_limits<float>::max(), goalX = 0, goalY = 0;
        for (const EntityState& p : players) {
            const PlayerStatus status = decodeStatus(p.extra);
            if (status.paused || status.grace) continue;
            if (calm_.count(p.id) != 0) continue;   // standing still: left to the night director
            const float px = p.x + p.width * 0.5f, py = p.y + p.height * 0.5f;
            const float d = std::hypot(px - cx, py - cy);
            if (d < best) { best = d; bat.target = p.id; goalX = px; goalY = py; }
        }
        if (!bat.target) {  // nobody to chase: fly home
            goalX = bat.homeX + t.width * 0.5f;
            goalY = bat.homeY + t.height * 0.5f;
        }
        const float dx = goalX - cx, dy = goalY - cy, d = std::hypot(dx, dy);
        const bool home = !bat.target && d < 4.0f;
        body.velocityX = d > 0.0001f && !home ? dx / d * kBatSpeed : 0.0f;
        body.velocityY = d > 0.0001f && !home ? dy / d * kBatSpeed : 0.0f;
        t.x += body.velocityX * dt;
        t.y += body.velocityY * dt;
    }
}

void VampireWorld::simulateShared(float dt, int64_t timeUs, const std::vector<EntityState>& players) {
    advanceMovers(timeUs);
    updateBats(dt, players);
}

std::vector<EntityState> VampireWorld::sharedStates() const {
    std::vector<EntityState> out;
    auto record = [&](ObjectId id, EntityKind kind, std::string extra) {
        EntityState e;
        const auto& t = scene_.get<Transform>(id);
        e.id = static_cast<uint32_t>(id);
        e.kind = kind;
        e.x = t.x; e.y = t.y; e.width = t.width; e.height = t.height;
        if (const auto* b = scene_.find<Body>(id)) { e.velocityX = b->velocityX; e.velocityY = b->velocityY; }
        e.rgba = engine::net::packColor(scene_.get<Renderable>(id).color);
        e.extra = std::move(extra);
        out.push_back(std::move(e));
    };
    for (auto id : scene_.view<SpinningStick, Transform>()) {
        char angle[32];
        std::snprintf(angle, sizeof angle, "angle=%.5f", scene_.get<SpinningStick>(id).angle);
        record(id, EntityKind::Object, angle);
    }
    for (auto id : scene_.view<Bat, Transform>()) {
        char seed[32];
        std::snprintf(seed, sizeof seed, "seed=%.2f", scene_.get<SpriteVisual>(id).seed);
        record(id, EntityKind::Object, seed);
    }
    for (auto id : scene_.view<Guide, Transform>()) {
        char extra[48];
        std::snprintf(extra, sizeof extra, "seed=%.2f guide=%u", scene_.get<SpriteVisual>(id).seed,
                      scene_.get<Guide>(id).owner);
        record(id, EntityKind::Object, extra);
    }
    return out;
}

// ---- the local survivor ----

std::optional<ObjectId> VampireWorld::deathZoneAt(const Transform& survivor) const {
    const Transform feet = feetOf(survivor);
    const float fx = feet.x + feet.width * 0.5f, fy = feet.y + feet.height * 0.5f;
    for (auto id : scene_.view<DeathZone, Transform>())
        if (contains(scene_.get<Transform>(id), fx, fy)) return id;
    return std::nullopt;
}

std::size_t VampireWorld::remotePlayerCount() const { return scene_.view<RemotePlayer>().size(); }

void VampireWorld::moveAndBlock(Transform& t, float dx, float dy) {
    // Axis by axis, so a survivor slides along walls instead of sticking.
    auto blockers = scene_.view<Collider, Transform>();
    auto resolve = [&](bool horizontal, float delta) {
        if (delta == 0.0f) return;
        for (auto id : blockers) {
            if (id == kLocalPlayer || scene_.find<Survivor>(id) || scene_.get<Collider>(id).trigger) continue;
            const auto& s = scene_.get<Transform>(id);
            if (!engine::object::overlaps(t, s)) continue;
            if (horizontal) t.x = delta > 0 ? s.x - t.width : s.x + s.width;
            else t.y = delta > 0 ? s.y - t.height : s.y + s.height;
        }
    };
    t.x += dx;
    resolve(true, dx);
    t.y += dy;
    resolve(false, dy);
    t.x = std::clamp(t.x, kWorldMargin, kWorldWidth - kWorldMargin - t.width);
    t.y = std::clamp(t.y, kWorldMargin, kWorldHeight - kWorldMargin - t.height);
}

void VampireWorld::pushByObstacles() {
    // A moving obstacle that has moved into the survivor pushes it out the
    // shortest way (the engine's collision manifold), then the fence clamps it.
    auto& t = scene_.get<Transform>(kLocalPlayer);
    for (auto id : scene_.view<MovingObstacle, Transform>()) {
        const auto m = engine::Collision::manifold(t.bounds(), scene_.get<Transform>(id).bounds());
        if (!m.colliding) continue;
        t.x += m.normal.x * m.depth;
        t.y += m.normal.y * m.depth;
    }
    t.x = std::clamp(t.x, kWorldMargin, kWorldWidth - kWorldMargin - t.width);
    t.y = std::clamp(t.y, kWorldMargin, kWorldHeight - kWorldMargin - t.height);
}

Event VampireWorld::step(float dt, const Controls& input, bool paused) {
    auto& s = scene_.get<Survivor>(kLocalPlayer);
    s.paused = paused;
    auto syncMovers = [&] {
        for (auto id : scene_.view<PreviousTransform, Transform>())
            scene_.get<PreviousTransform>(id).value = scene_.get<Transform>(id);
    };
    if (paused || dt <= 0.0f) {
        scene_.set(kLocalPlayer, Body{});
        syncMovers();
        return Event::None;
    }
    pushByObstacles();
    syncMovers();

    auto& t = scene_.get<Transform>(kLocalPlayer);
    auto& body = scene_.get<Body>(kLocalPlayer);
    s.graceSeconds = std::max(0.0, s.graceSeconds - dt);

    float mx = input.moveX, my = input.moveY;
    const float len = std::hypot(mx, my);
    if (len > 0.0001f) { mx /= len; my /= len; s.facingX = mx; s.facingY = my; }
    body.velocityX = mx * kMoveSpeed;
    body.velocityY = my * kMoveSpeed;

    // The hop is the "jump": about a second in the air, during which the death
    // zone does not catch you. Moving while hopping covers ~400 px, enough to
    // clear the pit; hopping in place just goes up and down.
    if (input.hop && !s.airborne()) s.hopSpeed = kHopSpeed;
    if (s.hopSpeed != 0.0f || s.airborne()) {
        s.hop += s.hopSpeed * dt;
        s.hopSpeed -= kHopGravity * dt;
        if (s.hop <= 0.0f) { s.hop = 0.0f; s.hopSpeed = 0.0f; }
    }
    moveAndBlock(t, body.velocityX * dt, body.velocityY * dt);

    if (!judgesDeaths_) return Event::None;  // the server / GameRules decide deaths
    if (!s.airborne()) {
        if (const auto zone = deathZoneAt(t)) {
            ++s.deaths;
            respawn(scene_.get<DeathZone>(*zone).destination);
            return Event::FellIn;
        }
    }
    // The spinning stick sweeps the ground: hop over it or go back to your spawn.
    if (!s.airborne()) {
        for (auto id : scene_.view<SpinningStick>()) {
            if (scene_.get<SpinningStick>(id).hits(t)) {
                ++s.deaths;
                respawn();
                return Event::Hit;
            }
        }
    }
    if (s.graceSeconds <= 0.0) {
        for (auto id : scene_.view<Bat, Transform>()) {
            if (engine::object::overlaps(t, scene_.get<Transform>(id))) {
                ++s.deaths;
                respawn();
                return Event::Caught;
            }
        }
    }
    return Event::None;
}

EntityState VampireWorld::localState(double survivalSeconds, double speed) const {
    const auto& t = scene_.get<Transform>(kLocalPlayer);
    const auto& b = scene_.get<Body>(kLocalPlayer);
    const auto& s = scene_.get<Survivor>(kLocalPlayer);
    EntityState e;
    e.id = networkId_;
    e.kind = EntityKind::Player;
    e.x = t.x; e.y = t.y; e.width = t.width; e.height = t.height;
    e.velocityX = b.velocityX; e.velocityY = b.velocityY;
    e.rgba = engine::net::packColor(scene_.get<Renderable>(kLocalPlayer).color);
    PlayerStatus status;
    status.facingX = s.facingX; status.facingY = s.facingY; status.hop = s.hop;
    status.paused = s.paused; status.grace = s.graceSeconds > 0.0;
    status.survivalSeconds = survivalSeconds; status.speed = speed; status.deaths = s.deaths;
    e.extra = encodeStatus(status);
    return e;
}

// ---- replication: snapshot -> scene ----

void VampireWorld::applySnapshot(const std::vector<EntityState>& states) {
    std::set<uint32_t> present;
    for (const EntityState& e : states) {
        const Transform t{e.x, e.y, e.width, e.height};
        if (e.kind == EntityKind::Player) {
            if (e.id == networkId_ || e.id == 0) continue;  // our own echo
            present.insert(e.id);
            const ObjectId local = ensureRemotePlayer(e.id);
            const PlayerStatus st = decodeStatus(e.extra);
            Survivor sv;
            sv.facingX = st.facingX; sv.facingY = st.facingY; sv.hop = st.hop; sv.paused = st.paused;
            sv.graceSeconds = st.grace ? 1.0 : 0.0; sv.survivalSeconds = st.survivalSeconds;
            sv.speed = st.speed; sv.deaths = st.deaths;
            scene_.set(local, t);
            scene_.set(local, Body{e.velocityX, e.velocityY, false});
            scene_.set(local, Renderable{engine::net::unpackColor(e.rgba)});
            scene_.set(local, sv);
        } else if (e.id >= kBatIdBase && e.id < kBatIdBase + 256) {
            if (!scene_.contains(e.id)) {
                float seed = 0.0f;
                if (const auto p = e.extra.find("seed="); p != std::string::npos)
                    seed = std::strtof(e.extra.c_str() + p + 5, nullptr);
                if (scene_.wasUsed(e.id)) scene_.recreate(e.id); else scene_.create(e.id);
                if (const auto g = e.extra.find("guide="); g != std::string::npos) {
                    scene_.set(e.id, Guide{static_cast<uint32_t>(std::strtoul(e.extra.c_str() + g + 6, nullptr, 10))});
                    scene_.set(e.id, SpriteVisual{SpriteSheet::Guide, seed});
                } else {
                    scene_.set(e.id, Bat{e.x, e.y, 0});
                    scene_.set(e.id, SpriteVisual{SpriteSheet::Bat, seed});
                }
                scene_.set(e.id, NetworkIdentity{0});
            }
            scene_.set(e.id, t);
            scene_.set(e.id, Body{e.velocityX, e.velocityY, false});
            scene_.set(e.id, Renderable{engine::net::unpackColor(e.rgba)});
        } else if (auto* stick = scene_.find<SpinningStick>(e.id)) {
            if (const auto p = e.extra.find("angle="); p != std::string::npos)
                stick->angle = std::strtof(e.extra.c_str() + p + 6, nullptr);
            scene_.set(e.id, stick->bounds());
        } else if (scene_.contains(e.id) && scene_.find<MovingObstacle>(e.id)) {
            scene_.set(e.id, t);  // a moving obstacle owned by the server
            scene_.set(e.id, Body{e.velocityX, e.velocityY, false});
        }
    }
    // A bat missing from the snapshot was removed by the server (a guide whose player moved).
    {
        std::set<uint32_t> shown;
        for (const EntityState& e : states) shown.insert(e.id);
        for (auto id : scene_.view<Bat>())
            if (!shown.count(static_cast<uint32_t>(id))) scene_.remove(id);
        for (auto id : scene_.view<Guide>())
            if (!shown.count(static_cast<uint32_t>(id))) scene_.remove(id);
    }
    // Disconnects: a player missing from the snapshot left the game.
    for (auto id : scene_.view<RemotePlayer>())
        if (!present.count(scene_.get<RemotePlayer>(id).networkId)) scene_.remove(id);
    scene_.flushRemovals();
}

} // namespace vampire
