#include "VampireRules.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <sstream>

namespace vampire {

using namespace engine::event;
using engine::net::EntityState;

namespace {

std::string joinLine(char tag, std::vector<std::string> tokens) {
    std::string line(1, tag);
    for (const auto& t : tokens) line += " " + t;
    return line;
}
std::pair<char, FieldReader> parseLine(const std::string& line) {
    std::istringstream in(line);
    std::string tag, token;
    in >> tag;
    std::vector<std::string> tokens;
    while (in >> token) tokens.push_back(token);
    if (tag.size() != 1) throw std::invalid_argument("Bad rules snapshot line: " + line);
    return {tag[0], FieldReader(tokens)};
}

} // namespace

GameRules::GameRules(EventManager& events, VampireWorld& world, RulesConfig config)
    : events_(events), world_(world), config_(config) {
    subscriptions_.push_back(events_.subscribe<InputEvent>([this](const InputEvent& e) { onInput(e); }));
    subscriptions_.push_back(events_.subscribe<CollisionEvent>([this](const CollisionEvent& e) { onCollision(e); }));
    subscriptions_.push_back(events_.subscribe<DeathEvent>([this](const DeathEvent& e) { onDeath(e); }));
    subscriptions_.push_back(events_.subscribe<SpawnEvent>([this](const SpawnEvent& e) { onSpawn(e); }));
}

GameRules::~GameRules() {
    for (const auto id : subscriptions_) events_.unsubscribe(id);
}

bool GameRules::isIdle(uint32_t player) const {
    const auto it = watch_.find(player);
    return it != watch_.end() && it->second.idle;
}
double GameRules::idleFor(uint32_t player) const {
    const auto it = watch_.find(player);
    return it == watch_.end() || !it->second.idle ? 0.0 : now_ - it->second.idleSince;
}

// ---- Input: what the night director watches --------------------------------------

void GameRules::onInput(const InputEvent& e) {
    // The network layer proved who sent this event (and, through the Input
    // event's authorize check, that the payload names that same player). The
    // rules still do not trust the content: only known actions, sane values, and
    // only from a player who is in the live world.
    const auto* info = events_.currentInfo();
    const bool remote = info && info->origin == Origin::Remote;
    const uint32_t player = remote ? info->source : e.playerId;
    if (remote) {
        const bool axis = e.action == "move_x" || e.action == "move_y";
        const bool flag = e.action == "hop" || e.action == "pause";
        bool ok = (axis || flag) && std::isfinite(e.value) && e.playerId == info->source;
        if (ok && axis) ok = std::fabs(e.value) <= 1.0f;
        if (ok && flag) ok = e.value == 0.0f || e.value == 1.0f;
        const auto known = watch_.find(player);
        if (ok && known != watch_.end() && known->second.paused && e.action != "pause") ok = false;  // watching a kill-cam
        if (!ok) {
            ++rejectedInputs_;
            if (config_.log) config_.log("[rules] rejected input '" + e.action + "' from player " + std::to_string(player));
            return;
        }
    }
    Watch& w = watch_[player];
    if (e.action == "move_x") w.axisX = e.value;
    else if (e.action == "move_y") w.axisY = e.value;
    const bool moving = w.axisX != 0.0f || w.axisY != 0.0f;
    if (e.action == "hop" && e.value > 0.0f) w.idleSince = now_;   // hopping in place is not standing still
    if (moving) {
        w.idle = false;
    } else if (!w.idle) {
        w.idle = true;
        w.idleSince = now_;
    }
    w.seen = true;
}

// ---- the per-tick part -------------------------------------------------------------

void GameRules::update(double nowSeconds, const std::vector<EntityState>& players) {
    now_ = nowSeconds;
    std::set<uint32_t> present;
    for (const auto& p : players) {
        if (p.kind != engine::net::EntityKind::Player) continue;
        present.insert(p.id);
        Watch& w = watch_[p.id];
        if (!w.seen) { w.seen = true; w.idle = true; w.idleSince = now_; }   // no input yet
        const PlayerStatus status = decodeStatus(p.extra);
        w.paused = status.paused;
        if (status.paused) w.idleSince = std::max(w.idleSince, now_);  // a kill-cam is not standing still
        direct(p, w);
        judge(p, w);
    }
    for (auto it = watch_.begin(); it != watch_.end();) {
        if (present.count(it->first)) { ++it; continue; }
        release(it->first);   // a player who left takes their guide with them
        it = watch_.erase(it);
    }
    updateCalm();
}

EntityState GameRules::baseline() const {
    EntityState e;
    e.id = kRulesStateId;
    e.kind = engine::net::EntityKind::Object;
    e.width = e.height = 1.0f;
    std::string extra = "rules";
    char buffer[64];
    for (const auto& [player, count] : deathCount_) {
        const auto spawn = lastSpawn_.at(player);
        std::snprintf(buffer, sizeof buffer, " d%u=%zu s%u=%.1f:%.1f", player, count, player, spawn.first, spawn.second);
        extra += buffer;
    }
    e.extra = std::move(extra);
    return e;
}

bool GameRules::hasGuide(uint32_t player) const {
    for (const auto& [bat, owner] : guides_) if (owner == player) return true;
    return false;
}

void GameRules::release(uint32_t player) {
    for (const auto& [bat, owner] : guides_)
        if (owner == player) { events_.raise(DeathEvent{bat, 0, "released"}); break; }
}

// The level's bats leave players who are standing still to the director.
void GameRules::updateCalm() {
    std::set<uint32_t> calm;
    for (const auto& [id, w] : watch_) if (w.idle) calm.insert(id);
    world_.setCalmPlayers(std::move(calm));
}

uint32_t GameRules::allocateBat() {
    while (nextBat_ < kBatIdBase + 256 && world_.scene().contains(nextBat_)) ++nextBat_;
    return nextBat_ < kBatIdBase + 256 ? nextBat_++ : 0;
}

// The night director: standing still attracts a bat.
void GameRules::direct(const EntityState& p, Watch& w) {
    if (!w.idle) {                 // moving: any guide talking to this player is released
        w.lastBat = now_;          // cooldown starts when the player moves
        release(p.id);
        return;
    }
    if (hasGuide(p.id) || now_ - w.idleSince < config_.idleSeconds) return;
    if (now_ - w.lastBat < config_.batCooldownSeconds || world_.batCount() >= config_.maxBats) return;
    const uint32_t id = allocateBat();
    if (!id) return;
    // Right next to the player (left of them if there is no room on the right).
    ++serial_;
    float x = p.x + p.width + 24.0f;
    if (x > kWorldWidth - kWorldMargin - 64.0f) x = p.x - 64.0f - 24.0f;
    float y = p.y + p.height - 84.0f;
    x = std::clamp(x, kWorldMargin, kWorldWidth - kWorldMargin - 64.0f);
    y = std::clamp(y, kWorldMargin, kWorldHeight - kWorldMargin - 84.0f);
    w.lastBat = now_;
    guides_[id] = p.id;          // remembered before the Spawn event is handled
    if (config_.log) config_.log("[director] player " + std::to_string(p.id) + " has stood still for " +
                                 std::to_string(static_cast<int>(now_ - w.idleSince)) + " s: sending a guide #" +
                                 std::to_string(id - kBatIdBase));
    events_.raise(SpawnEvent{id, "guide:" + std::to_string(p.id), x, y});
}

// Reported state in, CollisionEvent out. The same checks VampireWorld::step
// made on the client in Milestone 3, now made by the authority.
void GameRules::judge(const EntityState& p, Watch& w) {
    const PlayerStatus status = decodeStatus(p.extra);
    if (status.paused || now_ < w.immuneUntil) return;
    const Transform t{p.x, p.y, p.width, p.height};
    const bool airborne = status.hop > 0.0f;
    const Scene& scene = world_.scene();

    std::optional<ObjectId> hit;
    if (!airborne) {
        hit = world_.deathZoneAt(t);
        if (!hit) {
            for (auto id : scene.view<SpinningStick>())
                if (scene.get<SpinningStick>(id).hits(t)) { hit = id; break; }
        }
    }
    if (!hit && !status.grace) {
        for (auto id : scene.view<Bat, Transform>())
            if (engine::object::overlaps(t, scene.get<Transform>(id))) { hit = id; break; }
    }
    if (!hit) return;
    w.immuneUntil = now_ + config_.immuneSeconds;   // one death per respawn, even before the client has teleported
    events_.raise(CollisionEvent{p.id, *hit});
}

// ---- Collision -> Death -> Spawn --------------------------------------------------

void GameRules::onCollision(const CollisionEvent& e) {
    if (!watch_.count(static_cast<uint32_t>(e.a))) return;   // not a player: some other collision
    const Scene& scene = world_.scene();
    DeathEvent death{e.a, 0, ""};
    if (scene.find<DeathZone>(e.b)) death.cause = e.b == kPitZone ? "pit" : "grave";
    else if (scene.find<SpinningStick>(e.b)) death.cause = "stick";
    else if (scene.find<Bat>(e.b)) { death.cause = "bat"; death.killer = e.b; }
    else return;
    events_.raise(death);
}

void GameRules::onDeath(const DeathEvent& e) {
    if (e.entity >= kBatIdBase && e.entity < kBatIdBase + 256) {   // a bat went away, not a player
        world_.removeBat(static_cast<uint32_t>(e.entity));
        const auto owner = guides_.find(static_cast<uint32_t>(e.entity));
        if (config_.log && owner != guides_.end())
            config_.log("[director] guide #" + std::to_string(e.entity - kBatIdBase) + " removed (player " +
                        std::to_string(owner->second) + " " + e.cause + ")");
        guides_.erase(static_cast<uint32_t>(e.entity));
        return;
    }
    const uint32_t player = static_cast<uint32_t>(e.entity);
    const Scene& scene = world_.scene();
    // Death zones may send you to a designated spawn (0 = your own).
    ObjectId destination = 0;
    if (e.cause == "pit" && scene.find<DeathZone>(kPitZone)) destination = scene.get<DeathZone>(kPitZone).destination;
    if (e.cause == "grave" && scene.find<DeathZone>(kGraveZone)) destination = scene.get<DeathZone>(kGraveZone).destination;
    if (!destination) destination = startSpawnFor(player);
    const Transform& at = scene.get<Transform>(destination);
    release(player);   // the guide that was talking to them is done
    ++deathCount_[player];
    lastSpawn_[player] = {at.x, at.y};
    Watch& w = watch_[player];
    w.immuneUntil = now_ + config_.immuneSeconds;
    w.idle = true;
    w.idleSince = now_;
    ++deaths_;
    events_.raise(SpawnEvent{e.entity, "survivor", at.x, at.y});
}

void GameRules::onSpawn(const SpawnEvent& e) {
    if (e.kind.rfind("guide:", 0) != 0) return;
    const auto id = static_cast<uint32_t>(e.entity);
    const auto owner = static_cast<uint32_t>(std::strtoul(e.kind.c_str() + 6, nullptr, 10));
    guides_[id] = owner;   // clients that only see the event learn it too
    world_.addGuide(id, e.x, e.y, static_cast<float>(e.entity) * 0.37f, owner);
}

// ---- replay snapshot -----------------------------------------------------------------

std::vector<std::string> GameRules::capture() {
    std::vector<std::string> lines;
    {
        FieldWriter w;
        w.put("nextBat", nextBat_).put("serial", serial_).put("deaths", static_cast<std::uint64_t>(deaths_));
        lines.push_back(joinLine('G', w.take()));
    }
    for (const auto& [player, count] : deathCount_) {
        FieldWriter w;
        w.put("id", player).put("count", static_cast<std::uint64_t>(count))
         .put("x", lastSpawn_[player].first).put("y", lastSpawn_[player].second);
        lines.push_back(joinLine('D', w.take()));
    }
    for (const auto& [bat, owner] : guides_) {
        FieldWriter w;
        w.put("bat", bat).put("owner", owner);
        lines.push_back(joinLine('K', w.take()));
    }
    for (const auto& [id, v] : watch_) {
        FieldWriter w;
        w.put("id", id).put("seen", v.seen).put("idle", v.idle).put("ax", v.axisX).put("ay", v.axisY)
         .put("since", v.idleSince).put("bat", v.lastBat).put("immune", v.immuneUntil);
        lines.push_back(joinLine('P', w.take()));
    }
    return lines;
}

void GameRules::restore(const std::vector<std::string>& lines) {
    watch_.clear();
    guides_.clear();
    deathCount_.clear();
    lastSpawn_.clear();
    for (const auto& line : lines) {
        const auto [tag, f] = parseLine(line);
        if (tag == 'G') {
            nextBat_ = static_cast<uint32_t>(f.u64("nextBat"));
            serial_ = f.u64("serial");
            deaths_ = static_cast<std::size_t>(f.u64("deaths"));
        } else if (tag == 'D') {
            const auto id = static_cast<uint32_t>(f.u64("id"));
            deathCount_[id] = static_cast<std::size_t>(f.u64("count"));
            lastSpawn_[id] = {f.f32("x"), f.f32("y")};
        } else if (tag == 'K') {
            guides_[static_cast<uint32_t>(f.u64("bat"))] = static_cast<uint32_t>(f.u64("owner"));
        } else if (tag == 'P') {
            Watch v;
            v.seen = f.boolean("seen"); v.idle = f.boolean("idle");
            v.axisX = f.f32("ax"); v.axisY = f.f32("ay");
            v.idleSince = f.f64("since"); v.lastBat = f.f64("bat"); v.immuneUntil = f.f64("immune");
            watch_[static_cast<uint32_t>(f.u64("id"))] = v;
        }
    }
    updateCalm();
}

} // namespace vampire
