#include "RelicRunWorld.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace raghav_game {
using namespace engine::object;

namespace {
constexpr SDL_Color brick{145, 67, 50, 255}, amber{126, 98, 56, 255};

void visible(Scene& scene, ObjectId id, Transform t, SDL_Color color, bool solid = false) {
    scene.create(id);
    scene.set(id, t);
    scene.set(id, Renderable{color});
    if (solid) {
        scene.set(id, Collider{false});
    }
}
} // namespace

void buildLevel(Scene& scene) {
    for (unsigned i = 0; i < 4; ++i) {
        const auto id = kLevelBase + 1 + i;
        scene.create(id);
        scene.set(id, Transform{100.0f + 150.0f * i, 916, 48, 64});
        scene.set(id, SpawnPoint{});
    }
    const auto death = kLevelBase + 10;
    scene.create(death);
    scene.set(death, Transform{1920, 1040, 560, 180});
    scene.set(death, Collider{true});
    scene.set(death, DeathZone{kLevelBase + 1});
    const std::array<Transform, 25> platforms{
        {{0, 980, 1920, 100},  {2480, 980, 1360, 100}, {240, 840, 140, 40},  {490, 840, 140, 40},
         {780, 820, 360, 40},  {1290, 840, 140, 40},   {1540, 840, 140, 40}, {340, 700, 140, 40},
         {1130, 700, 140, 40}, {1440, 700, 140, 40},   {450, 570, 140, 40},  {760, 570, 120, 40},
         {1040, 570, 120, 40}, {1330, 570, 140, 40},   {250, 420, 120, 40},  {570, 420, 140, 40},
         {900, 420, 120, 40},  {1210, 420, 140, 40},   {1550, 420, 120, 40}, {700, 270, 120, 40},
         {900, 270, 120, 40},  {1100, 270, 120, 40},   {2780, 560, 200, 40}, {3020, 420, 160, 40},
         {3260, 270, 180, 40}}};
    for (unsigned i = 0; i < platforms.size(); ++i) {
        visible(scene, kLevelBase + 100 + i, platforms[i], i % 2 ? amber : brick, true);
    }
    visible(scene, kShuttleId, {1960, 840, 160, 30}, {229, 188, 100, 255}, true);
    scene.set(kShuttleId, MovementPath{1960, 840, 2320, 840, 6'000'000});
    visible(scene, kLiftId, {2600, 840, 160, 30}, {160, 210, 110, 255}, true);
    scene.set(kLiftId, MovementPath{2600, 840, 2600, 560, 8'000'000});
    visible(scene, kPatrolId, {820, 756, 52, 64}, {255, 154, 46, 255});
    scene.set(kPatrolId, Hazard{});
    scene.set(kPatrolId, MovementPath{820, 756, 1048, 756, 3'400'000});
    for (const auto id : scene.view<MovementPath>()) {
        scene.set(id, PreviousTransform{scene.get<Transform>(id)});
        scene.set(id, NetworkIdentity{});
    }
    for (unsigned i = 0; i < 2; ++i) {
        const auto id = kLevelBase + 200 + i;
        visible(scene, id, {i == 0 ? 680.0f : 1500.0f, 932, 88, 48}, {255, 79, 18, 255});
        scene.set(id, Hazard{});
        scene.set(id, Collider{true});
    }
    const std::array<SDL_FPoint, 15> jewels{{{296, 800},
                                             {1596, 800},
                                             {376, 660},
                                             {1496, 660},
                                             {1206, 660},
                                             {486, 530},
                                             {806, 530},
                                             {1406, 530},
                                             {1126, 530},
                                             {296, 380},
                                             {606, 380},
                                             {946, 380},
                                             {1286, 380},
                                             {1596, 380},
                                             {946, 230}}};
    for (unsigned i = 0; i < jewels.size(); ++i) {
        const auto id = kLevelBase + 300 + i;
        visible(scene, id, {jewels[i].x, jewels[i].y, 28, 28},
                i % 2 ? SDL_Color{116, 244, 142, 255} : SDL_Color{36, 230, 255, 255});
        scene.set(id, Collectible{});
        scene.set(id, Collider{true});
    }
    visible(scene, kLevelBase + 400, {3300, 202, 40, 56}, {255, 214, 43, 255});
    scene.set(kLevelBase + 400, Collectible{true, false});
    scene.set(kLevelBase + 400, Collider{true});
    visible(scene, kLevelBase + 401, {1740, 884, 56, 96}, {255, 45, 40, 255});
    scene.set(kLevelBase + 401, Exit{});
    scene.set(kLevelBase + 401, Collider{true});
    visible(scene, kSwitch, kSwitchBounds, {80, 180, 255, 255});
    scene.set(kSwitch, Collider{true});
    visible(scene, kBridge, {1920, 980, 560, 36}, {70, 220, 170, 255}, true);
    scene.get<Renderable>(kBridge).visible = false;
}

void advancePaths(Scene& scene, std::int64_t timeUs) {
    for (const auto id : scene.view<MovementPath, Transform>()) {
        auto& t = scene.get<Transform>(id);
        scene.set(id, PreviousTransform{t});
        t = scene.get<MovementPath>(id).at(timeUs, t.width, t.height);
    }
}

RelicRunWorld::RelicRunWorld(bool withPlayer, engine::time::Timeline* timeline)
    : events_(timeline ? *timeline : fallbackTime_) {
    buildLevel(scene_);
    if (withPlayer) {
        visible(scene_, kLocalPlayer, {100, 916, 48, 64}, {74, 225, 255, 255});
        scene_.set(kLocalPlayer, Body{0, 0, true});
        scene_.set(kLocalPlayer, PlayerTag{});
        scene_.set(kLocalPlayer, Collider{false});
        scene_.set(kLocalPlayer, NetworkIdentity{});
    }
    events_.subscribe<RunInput>([this](const RunInput& e) { controls_ = e.controls; });
    events_.subscribe<RunCollision>([this](const RunCollision& e) { onCollision(e); });
    events_.subscribe<RunDeath>([this](const RunDeath& e) {
        if (e.generation == generation_) {
            events_.raise(RunSpawn{e.destination, e.generation}, engine::event::Priority::High);
        }
    });
    events_.subscribe<RunSpawn>([this](const RunSpawn& e) {
        if (e.generation == generation_) {
            resetAt(e.destination);
            ++generation_;
            resetInStep_ = true;
        }
    });
    events_.subscribe<GateOpened>([this](const GateOpened& e) {
        if (e.revision <= gateRevision_) {
            return;
        }
        gateRevision_ = e.revision;
        scene_.get<Renderable>(kBridge).visible = true;
        scene_.get<Renderable>(kSwitch).color = {70, 220, 170, 255};
    });
    if (withPlayer) {
        restart();
    }
}

void RelicRunWorld::assignPlayer(std::uint32_t owner) {
    if (owner == owner_ || owner == 0) {
        return;
    }
    owner_ = owner;
    assignedSpawn_ = kLevelBase + 1 + (owner - 1) % 4;
    scene_.get<NetworkIdentity>(kLocalPlayer).owner = owner;
    constexpr std::array<SDL_Color, 4> colors{
        {{74, 225, 255, 255}, {255, 130, 215, 255}, {170, 255, 110, 255}, {255, 210, 100, 255}}};
    scene_.get<Renderable>(kLocalPlayer).color = colors[(owner - 1) % colors.size()];
    restart();
}

void RelicRunWorld::restart(ObjectId spawn) {
    events_.raise(RunSpawn{spawn, generation_}, engine::event::Priority::High);
    dispatchPhase();
}

void RelicRunWorld::dispatchPhase() {
    if (events_.dispatchDue() == 1024) {
        throw std::runtime_error("Relic Run event phase exceeded its budget");
    }
}

void RelicRunWorld::resetAt(ObjectId spawn) {
    const auto destination = spawn ? spawn : assignedSpawn_;
    if (!scene_.find<SpawnPoint>(destination)) {
        throw std::invalid_argument("Death destination is not a spawn");
    }
    auto& t = scene_.get<Transform>(kLocalPlayer);
    const auto& start = scene_.get<Transform>(destination);
    t.x = start.x;
    t.y = start.y;
    scene_.set(kLocalPlayer, Body{0, 0, true});
    progress_.reset();
    support_ = 0;
    grounded_ = true;
    controls_ = {};
    for (auto id : scene_.view<Collectible, Renderable>()) {
        scene_.get<Collectible>(id).collected = false;
        scene_.get<Renderable>(id).visible = true;
    }
    scene_.get<Renderable>(kLevelBase + 401).color = {255, 45, 40, 255};
}

engine::Entity RelicRunWorld::player() const {
    const auto& t = scene_.get<Transform>(kLocalPlayer);
    const auto& b = scene_.get<Body>(kLocalPlayer);
    engine::Entity result(t.x, t.y, t.width, t.height, scene_.get<Renderable>(kLocalPlayer).color);
    result.velocityX = b.velocityX;
    result.velocityY = b.velocityY;
    result.affectedByGravity = b.gravity;
    return result;
}

void RelicRunWorld::applyRemote(std::uint32_t id, const engine::Entity& value, bool playerObject) {
    ObjectId local = id;
    if (playerObject) {
        for (auto candidate : scene_.view<RemotePlayer>()) {
            if (scene_.get<RemotePlayer>(candidate).networkId == id) {
                local = candidate;
            }
        }
        if (!scene_.contains(local) && scene_.wasUsed(local)) {
            local = ++nextRemoteId_;
        }
    }
    if (!scene_.contains(local)) {
        scene_.create(local);
    }
    if (const auto* old = scene_.find<Transform>(local)) {
        // Preserve the first unconsumed position if multiple packets are merged.
        if (!scene_.find<PreviousTransform>(local)) {
            scene_.set(local, PreviousTransform{*old});
        }
    }
    scene_.set(local, Transform{value.x, value.y, value.width, value.height});
    scene_.set(local, Renderable{value.color});
    if (playerObject) {
        scene_.set(local, RemotePlayer{id});
    }
    scene_.set(local, NetworkIdentity{playerObject ? id : 0});
}

void RelicRunWorld::retainRemotePlayers(const std::vector<std::uint32_t>& ids) {
    const std::set<ObjectId> keep(ids.begin(), ids.end());
    for (auto id : scene_.view<RemotePlayer>()) {
        if (!keep.count(scene_.get<RemotePlayer>(id).networkId)) {
            scene_.remove(id);
        }
    }
    scene_.flushRemovals();
}

void RelicRunWorld::integrate(float dt) {
    auto& t = scene_.get<Transform>(kLocalPlayer);
    auto& b = scene_.get<Body>(kLocalPlayer);
    const auto previous = t;
    if (b.gravity) {
        b.velocityY += 980 * dt;
    }
    t.x = std::clamp(t.x + b.velocityX * dt, 0.0f, kWorldWidth - t.width);
    t.y += b.velocityY * dt;
    grounded_ = false;
    support_ = 0;
    float top = kWorldHeight + 1000;
    ObjectId landing = 0;
    for (auto id : scene_.view<Transform, Collider>()) {
        if (id == kLocalPlayer) {
            continue;
        }
        if (id == kBridge && !gateOpen()) {
            continue;
        }
        if (scene_.get<Collider>(id).trigger) {
            continue;
        }
        const auto& platform = scene_.get<Transform>(id);
        const auto* old = scene_.find<PreviousTransform>(id);
        const float oldTop = old ? old->value.y : platform.y;
        const float relative =
            (t.y + t.height - previous.y - previous.height) - (platform.y - oldTop);
        if (t.x < platform.x + platform.width && t.x + t.width > platform.x &&
            previous.y + previous.height <= oldTop + 2 && t.y + t.height >= platform.y &&
            relative >= 0 && platform.y < top) {
            top = platform.y;
            landing = id;
        }
    }
    if (landing) {
        events_.raise(RunCollision{landing, ContactKind::Landing, generation_, top});
    }
    dispatchPhase();
}

void RelicRunWorld::onCollision(const RunCollision& e) {
    if (e.generation != generation_) {
        return;
    }
    switch (e.kind) {
    case ContactKind::Landing: {
        if (!scene_.find<Collider>(e.target)) {
            return;
        }
        auto& t = scene_.get<Transform>(kLocalPlayer);
        t.y = e.top - t.height;
        scene_.get<Body>(kLocalPlayer).velocityY = 0;
        support_ = e.target;
        grounded_ = true;
        break;
    }
    case ContactKind::DeathZone:
        if (const auto* zone = scene_.find<DeathZone>(e.target)) {
            events_.raise(RunDeath{zone->destination, generation_}, engine::event::Priority::High);
        }
        break;
    case ContactKind::Hazard:
    case ContactKind::Fall:
        events_.raise(RunDeath{0, generation_}, engine::event::Priority::High);
        break;
    case ContactKind::Collectible: {
        auto* c = scene_.find<Collectible>(e.target);
        if (!c || c->collected) {
            return;
        }
        c->collected = true;
        scene_.get<Renderable>(e.target).visible = false;
        if (c->relic) {
            progress_.collectRelic();
        } else {
            progress_.collectJewel();
        }
        break;
    }
    case ContactKind::Exit:
        progress_.tryExit();
        break;
    case ContactKind::Switch:
        if (!gateOpen()) {
            if (networked_) {
                events_.raise(SwitchTouched{});
            } else {
                events_.raise(GateOpened{1});
            }
        }
        break;
    }
}

bool RelicRunWorld::interact() {
    const auto& t = scene_.get<Transform>(kLocalPlayer);
    for (auto id : scene_.view<DeathZone, Transform>()) {
        if (overlaps(t, scene_.get<Transform>(id))) {
            events_.raise(RunCollision{id, ContactKind::DeathZone, generation_},
                          engine::event::Priority::High);
            dispatchPhase();
            return true;
        }
    }
    for (auto id : scene_.view<Hazard, Transform>()) {
        if (overlaps(t, scene_.get<Transform>(id))) {
            events_.raise(RunCollision{id, ContactKind::Hazard, generation_},
                          engine::event::Priority::High);
            dispatchPhase();
            return true;
        }
    }
    if (t.y > kWorldHeight + 180) {
        events_.raise(RunCollision{0, ContactKind::Fall, generation_},
                      engine::event::Priority::High);
        dispatchPhase();
        return true;
    }
    for (auto id : scene_.view<Collectible, Transform>()) {
        auto& c = scene_.get<Collectible>(id);
        if (!c.collected && overlaps(t, scene_.get<Transform>(id))) {
            events_.raise(RunCollision{id, ContactKind::Collectible, generation_});
        }
    }
    // Collectibles must be applied before an exit contact in the same substep.
    dispatchPhase();
    scene_.get<Renderable>(kLevelBase + 401).color =
        progress_.hasRelic() ? SDL_Color{55, 255, 105, 255} : SDL_Color{255, 45, 40, 255};
    if (overlaps(t, scene_.get<Transform>(kLevelBase + 401))) {
        events_.raise(RunCollision{kLevelBase + 401, ContactKind::Exit, generation_});
    }
    if (overlaps(t, scene_.get<Transform>(kSwitch))) {
        events_.raise(RunCollision{kSwitch, ContactKind::Switch, generation_});
    }
    dispatchPhase();
    return false;
}

bool RelicRunWorld::step(float dt, Controls input, std::int64_t worldTimeUs, bool networked) {
    if (!std::isfinite(dt) || dt < 0) {
        throw std::invalid_argument("Invalid simulation delta");
    }
    networked_ = networked;
    resetInStep_ = false;
    events_.raise(RunInput{input});
    dispatchPhase(); // input is consumed before movement, including at dt == 0
    if (!networked) {
        advancePaths(scene_, worldTimeUs);
    }
    if (controls_.restart) {
        restart();
        return true;
    }
    auto& t = scene_.get<Transform>(kLocalPlayer);
    auto& b = scene_.get<Body>(kLocalPlayer);
    if (support_) {
        const auto* platform = scene_.find<Transform>(support_);
        const auto* old = scene_.find<PreviousTransform>(support_);
        const auto* previous = old ? &old->value : platform;
        if (platform && previous && t.x < previous->x + previous->width &&
            t.x + t.width > previous->x && std::abs(t.y + t.height - previous->y) < 3) {
            t.x += platform->x - previous->x;
            t.y += platform->y - previous->y;
        } else {
            support_ = 0;
            grounded_ = false;
        }
    }
    bool reset = false;
    if (!progress_.completed() && dt > 0) {
        b.velocityX = std::clamp(controls_.horizontal, -1.0f, 1.0f) * 320;
        if (controls_.jump && grounded_) {
            b.velocityY = -650;
            support_ = 0;
            grounded_ = false;
        }
        const int steps = std::max(1, static_cast<int>(std::ceil(std::min(dt, 0.1f) * 120)));
        for (int i = 0; i < steps; ++i) {
            integrate(std::min(dt, 0.1f) / steps);
            // Subsequent substeps see stationary current platform geometry.
            for (auto id : scene_.view<PreviousTransform, Transform>()) {
                scene_.get<PreviousTransform>(id).value = scene_.get<Transform>(id);
            }
            if (interact()) {
                reset = true;
                break;
            }
            if (progress_.completed()) {
                b.velocityX = b.velocityY = 0;
                break;
            }
        }
    }
    for (auto id : scene_.view<PreviousTransform, Transform>()) {
        scene_.get<PreviousTransform>(id).value = scene_.get<Transform>(id);
    }
    return reset || resetInStep_;
}

RunSnapshot RelicRunWorld::capture() const {
    RunSnapshot out;
    out.progress = progress_;
    out.owner = owner_;
    out.spawn = assignedSpawn_;
    out.support = support_;
    out.nextRemote = nextRemoteId_;
    out.generation = generation_;
    out.gateRevision = gateRevision_;
    out.grounded = grounded_;
    for (auto id : scene_.view<Transform>()) {
        RunObjectState o{id, scene_.get<Transform>(id), {}, {}, {}, {}, {}, {}};
        if (auto* v = scene_.find<Body>(id)) {
            o.body = *v;
        }
        if (auto* v = scene_.find<Renderable>(id)) {
            o.visual = *v;
        }
        if (auto* v = scene_.find<PreviousTransform>(id)) {
            o.previous = *v;
        }
        if (auto* v = scene_.find<NetworkIdentity>(id)) {
            o.identity = *v;
        }
        if (auto* v = scene_.find<RemotePlayer>(id)) {
            o.remote = *v;
        }
        if (auto* v = scene_.find<Collectible>(id)) {
            o.collectible = *v;
        }
        out.objects.push_back(std::move(o));
    }
    return out;
}

void RelicRunWorld::restore(const RunSnapshot& in) {
    // Restore is used only by a separate playback world. Rebuilding its static
    // scene removes components/membership left over from a later frame.
    scene_ = Scene{};
    buildLevel(scene_);
    for (const auto& o : in.objects) {
        if (!scene_.contains(o.id)) {
            scene_.create(o.id);
        }
        scene_.set(o.id, o.transform);
        if (o.body) {
            scene_.set(o.id, *o.body);
        }
        if (o.visual) {
            scene_.set(o.id, *o.visual);
        }
        if (o.previous) {
            scene_.set(o.id, *o.previous);
        }
        if (o.identity) {
            scene_.set(o.id, *o.identity);
        }
        if (o.remote) {
            scene_.set(o.id, *o.remote);
        }
        if (o.collectible) {
            scene_.set(o.id, *o.collectible);
        }
    }
    scene_.set(kLocalPlayer, PlayerTag{});
    scene_.set(kLocalPlayer, Collider{false});
    progress_ = in.progress;
    owner_ = in.owner;
    assignedSpawn_ = in.spawn;
    support_ = in.support;
    nextRemoteId_ = in.nextRemote;
    generation_ = in.generation;
    gateRevision_ = in.gateRevision;
    grounded_ = in.grounded;
    controls_ = {};
    events_.discardIf([](const auto&, const auto&) { return true; });
}
} // namespace raghav_game
