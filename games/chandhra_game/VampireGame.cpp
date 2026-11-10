#include "VampireGame.hpp"

#include <cstdlib>
#include <sstream>

namespace vampire {

using namespace engine::event;
using engine::net::EntityState;
using engine::net::NetworkEventBridge;

// ---- VampireStateProvider ---------------------------------------------------------

namespace {
std::string line(char tag, ObjectId id, std::vector<std::string> tokens) {
    std::string out(1, tag);
    out += " " + std::to_string(id);
    for (const auto& t : tokens) out += " " + t;
    return out;
}
} // namespace

std::vector<std::string> VampireStateProvider::capture() {
    const Scene& scene = world_.scene();
    std::vector<std::string> lines;
    for (auto id : scene.view<Survivor>()) {
        const auto& s = scene.get<Survivor>(id);
        FieldWriter w;
        w.put("fx", s.facingX).put("fy", s.facingY).put("hop", s.hop).put("hs", s.hopSpeed)
         .put("paused", s.paused).put("grace", s.graceSeconds).put("time", s.survivalSeconds)
         .put("speed", s.speed).put("deaths", s.deaths);
        lines.push_back(line('S', id, w.take()));
    }
    for (auto id : scene.view<Bat>()) {
        const auto& b = scene.get<Bat>(id);
        FieldWriter w;
        w.put("hx", b.homeX).put("hy", b.homeY).put("target", b.target).put("owner", b.owner);
        lines.push_back(line('B', id, w.take()));
    }
    for (auto id : scene.view<Guide>()) {
        FieldWriter w;
        w.put("owner", scene.get<Guide>(id).owner);
        lines.push_back(line('G', id, w.take()));
    }
    for (auto id : scene.view<RemotePlayer>()) {
        FieldWriter w;
        w.put("net", scene.get<RemotePlayer>(id).networkId);
        lines.push_back(line('R', id, w.take()));
    }
    for (auto id : scene.view<SpriteVisual>()) {
        const auto& v = scene.get<SpriteVisual>(id);
        FieldWriter w;
        w.put("sheet", static_cast<int>(v.sheet)).put("seed", v.seed);
        lines.push_back(line('V', id, w.take()));
    }
    for (auto id : scene.view<SpinningStick>()) {
        FieldWriter w;
        w.put("angle", scene.get<SpinningStick>(id).angle);
        lines.push_back(line('T', id, w.take()));
    }
    return lines;
}

void VampireStateProvider::restore(const std::vector<std::string>& lines) {
    Scene& scene = world_.scene();
    for (const auto& text : lines) {
        std::istringstream in(text);
        std::string tag;
        ObjectId id = 0;
        in >> tag >> id;
        std::vector<std::string> tokens;
        std::string token;
        while (in >> token) tokens.push_back(token);
        if (tag.size() != 1 || !scene.contains(id)) continue;
        const FieldReader f(tokens);
        switch (tag[0]) {
            case 'S': {
                Survivor s;
                s.facingX = f.f32("fx"); s.facingY = f.f32("fy"); s.hop = f.f32("hop"); s.hopSpeed = f.f32("hs");
                s.paused = f.boolean("paused"); s.graceSeconds = f.f64("grace"); s.survivalSeconds = f.f64("time");
                s.speed = f.f64("speed"); s.deaths = static_cast<uint32_t>(f.u64("deaths"));
                scene.set(id, s);
                break;
            }
            case 'B': scene.set(id, Bat{f.f32("hx"), f.f32("hy"), static_cast<uint32_t>(f.u64("target")), static_cast<uint32_t>(f.u64("owner"))}); break;
            case 'G': scene.set(id, Guide{static_cast<uint32_t>(f.u64("owner"))}); break;
            case 'R': scene.set(id, RemotePlayer{static_cast<uint32_t>(f.u64("net"))}); break;
            case 'V': scene.set(id, SpriteVisual{static_cast<SpriteSheet>(f.u64("sheet")), f.f32("seed")}); break;
            case 'T': if (auto* stick = scene.find<SpinningStick>(id)) stick->angle = f.f32("angle"); break;
            default: break;
        }
    }
}

// ---- VampireGame --------------------------------------------------------------------

VampireGame::VampireGame(engine::time::Timeline& gameTime, GameConfig config, Sender send)
    : config_(config),
      events_(gameTime),
      world_(/*authority=*/config.offline, /*withLocalPlayer=*/true),
      sceneState_(world_.scene()),
      gameState_(world_),
      replay_(events_, registry_) {
    registerCoreEvents(registry_);
    world_.setJudgesDeaths(false);   // deaths arrive as events from the authority

    replay_.addStateProvider("scene", sceneState_);   // order matters: objects first,
    replay_.addStateProvider("game", gameState_);     // then their game components
    replay_.setKeyframeInterval(config_.keyframeInterval);
    replay_.setRollingWindow(config_.killCamFrames);
    replay_.setPlaybackListener([this](bool playing) { onPlayback(playing); });

    if (config_.offline) {
        world_.assignPlayer(1);
        rules_ = std::make_unique<GameRules>(events_, world_, config_.rules);
        replay_.addStateProvider("rules", *rules_);
        inputs_ = std::make_unique<InputEventSystem>(1);
    } else {
        bridge_ = std::make_unique<NetworkEventBridge>(events_, registry_, NetworkEventBridge::Role::Client,
                                                       std::move(send), [this] { return world_.networkId(); });
    }
    events_.subscribe<InputEvent>([this](const InputEvent& e) { onInput(e); });
    events_.subscribe<DeathEvent>([this](const DeathEvent& e) { onDeath(e); });
    events_.subscribe<SpawnEvent>([this](const SpawnEvent& e) { onSpawn(e); });
}

VampireGame::~VampireGame() = default;

void VampireGame::assignPlayer(std::uint32_t networkId) {
    if (networkId == 0 || networkId == world_.networkId()) return;
    world_.assignPlayer(networkId);
    baselined_ = false;
    appliedDeaths_ = 0;
    mismatchSince_ = -1;
    inputs_ = std::make_unique<InputEventSystem>(networkId);
    if (replay_.isRecording()) replay_.stopRecording();   // a new life: start a clean recording
}

void VampireGame::receiveEvent(const engine::net::Message& message) {
    if (bridge_) bridge_->receive(0, message);
}

void VampireGame::applySnapshot(const std::vector<EntityState>& states) {
    if (replaying_ || config_.offline) return;
    world_.applySnapshot(states);
    for (const EntityState& e : states) if (e.id == kRulesStateId) reconcile(e.extra);
}

// Events are announcements that can be lost; the baseline in the snapshot is
// the record. First sight of it only sets the baseline (so a late join or a
// reconnect does not replay old deaths). Later, if the server has counted a
// death of mine that no Death event told me about for 1.5 s (longer than the
// server repeats events), I catch up: respawn where the server put me.
void VampireGame::reconcile(const std::string& extra) {
    const std::uint32_t me = world_.networkId();
    if (me == 0) return;
    std::size_t serverDeaths = 0;
    float spawnX = 0, spawnY = 0;
    bool haveSpawn = false;
    std::istringstream in(extra);
    std::string token;
    const std::string deathKey = "d" + std::to_string(me) + "=", spawnKey = "s" + std::to_string(me) + "=";
    while (in >> token) {
        if (token.rfind(deathKey, 0) == 0) serverDeaths = std::strtoull(token.c_str() + deathKey.size(), nullptr, 10);
        else if (token.rfind(spawnKey, 0) == 0) {
            char* end = nullptr;
            spawnX = std::strtof(token.c_str() + spawnKey.size(), &end);
            if (end && *end == ':') { spawnY = std::strtof(end + 1, nullptr); haveSpawn = true; }
        }
    }
    if (!baselined_) { appliedDeaths_ = serverDeaths; baselined_ = true; return; }
    if (serverDeaths <= appliedDeaths_) { mismatchSince_ = -1; return; }
    if (mismatchSince_ < 0) { mismatchSince_ = nowUs_; return; }
    if (nowUs_ - mismatchSince_ < 1'500'000) return;   // the Death event may still be on its way
    appliedDeaths_ = serverDeaths;
    mismatchSince_ = -1;
    ++recovered_;
    ++deaths_;
    lastCause_ = "missed";
    flash_ = true;
    world_.countDeath();
    if (haveSpawn) world_.respawnAt(spawnX, spawnY);
    world_.scene().get<Survivor>(kLocalPlayer).survivalSeconds = 0.0;
}

double VampireGame::survivalSeconds() const {
    return world_.scene().get<Survivor>(kLocalPlayer).survivalSeconds;
}

EntityState VampireGame::reportedState() const {
    // While the kill-cam plays, the local survivor is running through the
    // recording. Other players must not see that: they keep seeing this player
    // standing at the respawn point, marked paused so the bats and the server
    // leave them alone.
    EntityState state = replaying_ ? frozen_ : world_.localState(survivalSeconds(), speed_);
    if (replaying_) {
        PlayerStatus status = decodeStatus(state.extra);
        status.paused = true;
        state.extra = encodeStatus(status);
    }
    return state;
}

void VampireGame::raiseInput(const Controls& c, bool paused) {
    if (!inputs_) return;
    inputs_->set(events_, "move_x", paused ? 0.0f : c.moveX);
    inputs_->set(events_, "move_y", paused ? 0.0f : c.moveY);
    inputs_->set(events_, "hop", c.hop && !paused ? 1.0f : 0.0f);
    inputs_->set(events_, "pause", paused ? 1.0f : 0.0f);
}

void VampireGame::tick(float dt, std::int64_t timeUs, const Controls& controls, bool paused) {
    nowUs_ = timeUs;
    if (bridge_) bridge_->pump();
    if (!replay_.isPlaying()) {
        raiseInput(controls, paused);
        if (ready() && !replay_.isRecording()) replay_.startRecording();
    }
    replay_.beginFrame(dt, timeUs);
    ReplayController::FrameInput frame;
    while (replay_.nextFrame(frame)) {
        simulate(frame.dt, frame.timeUs);
        events_.dispatchDue();
    }
}

void VampireGame::simulate(float dt, std::int64_t timeUs) {
    auto& survivor = world_.scene().get<Survivor>(kLocalPlayer);
    if (!paused_) survivor.survivalSeconds += dt;
    const auto me = [&] { return world_.localState(survivor.survivalSeconds, speed_); };
    if (config_.offline) world_.simulateShared(dt, timeUs, {me()});
    world_.step(dt, controls_, paused_);   // movement only; the authority decides deaths
    controls_.hop = false;
    world_.updateScroll();
    if (rules_) rules_->update(static_cast<double>(timeUs) / 1e6, {me()});
}

// ---- handlers ---------------------------------------------------------------------------

void VampireGame::onInput(const InputEvent& e) {
    if (e.playerId != world_.networkId()) return;   // somebody else's keys
    if (e.action == "move_x") controls_.moveX = e.value;
    else if (e.action == "move_y") controls_.moveY = e.value;
    else if (e.action == "hop") controls_.hop = controls_.hop || e.value > 0.0f;
    else if (e.action == "pause") paused_ = e.value > 0.0f;
}

void VampireGame::onDeath(const DeathEvent& e) {
    if (e.entity != world_.networkId()) return;
    world_.countDeath();
    if (replaying_) return;   // the kill-cam shows deaths again; it does not count them
    ++deaths_;
    ++appliedDeaths_;
    lastCause_ = e.cause;
    flash_ = true;
}

void VampireGame::onSpawn(const SpawnEvent& e) {
    if (e.kind.rfind("guide:", 0) == 0) {   // a guide appeared; is it for me?
        const auto owner = static_cast<std::uint32_t>(std::strtoul(e.kind.c_str() + 6, nullptr, 10));
        if (owner == world_.networkId() && !replaying_) guideCall_ = true;
        return;
    }
    if (e.kind != "survivor" || e.entity != world_.networkId()) return;
    world_.respawnAt(e.x, e.y);
    world_.scene().get<Survivor>(kLocalPlayer).survivalSeconds = 0.0;
    if (replaying_) return;
    // The in-game trigger: a death ends the life, so show how it happened.
    // The respawn is already applied, so the world restored after the
    // kill-cam is the respawned one. Others keep seeing this spot meanwhile.
    frozen_ = world_.localState(0.0, speed_);
    events_.raise(StopRecordingEvent{});
    events_.raise(StartPlaybackEvent{});
}

void VampireGame::onPlayback(bool playing) {
    replaying_ = playing;
    if (bridge_) bridge_->setEnabled(!playing);
    if (playing) { ++killCams_; return; }
    controls_ = Controls{};            // keys held before/while it played must not stick
    paused_ = false;
    if (inputs_) inputs_->reset();
}

// ---- VampireAuthority ---------------------------------------------------------------------

VampireAuthority::VampireAuthority(VampireWorld& world, Broadcast broadcast, RulesConfig config)
    : world_(world),
      real_(engine::time::systemClock()),
      game_(real_, engine::time::kGameTicAtNormalSpeed),
      events_(game_),
      rules_((registerCoreEvents(registry_), events_), world_, config) {
    bridge_ = std::make_unique<NetworkEventBridge>(events_, registry_, NetworkEventBridge::Role::Server,
                                                   std::move(broadcast), [] { return 0u; });
}

void VampireAuthority::receive(std::uint32_t clientId, const engine::net::Message& message) {
    bridge_->receive(clientId, message);
}

std::vector<EntityState> VampireAuthority::tick(float dt, std::int64_t serverTimeUs,
                                                const std::vector<EntityState>& players) {
    bridge_->pump();                                   // clients' Input events
    world_.simulateShared(dt, serverTimeUs, players);  // stick, bats
    rules_.update(static_cast<double>(serverTimeUs) / 1e6, players);
    events_.dispatchDue();                             // Collision -> Death -> Spawn; the bridge sends them
    auto shared = world_.sharedStates();               // the baseline: persistent state rides in every snapshot
    shared.push_back(rules_.baseline());
    return shared;
}

} // namespace vampire
