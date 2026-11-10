// Milestone 4 engine tests that need no sockets: manager additions, event
// registry, wire compatibility, NetworkEventBridge rules, replay.
#include "engine/event/CoreEvents.hpp"
#include "engine/event/EventManager.hpp"
#include "engine/event/ReplayController.hpp"
#include "engine/net/NetworkEventBridge.hpp"
#include "engine/net/Protocol.hpp"
#include "engine/net/WireCodec.hpp"

#include <functional>
#include <iostream>
#include <thread>

using namespace engine;
using namespace engine::event;
using engine::net::Message;
using engine::net::NetworkEventBridge;
using engine::time::ManualClock;
using engine::time::Timeline;

namespace {

void require(bool ok, const std::string& why) { if (!ok) throw std::runtime_error(why); }

struct Ping { int n = 0; };
constexpr std::int64_t kFrameNs = 100'000'000;  // 100 ms per simulated frame

// ---------------------------------------------------------------- manager

void managerAdditions() {
    ManualClock clock; Timeline tl(clock, 1000); EventManager ev(tl);
    std::vector<std::string> log;
    ev.subscribe<Ping>([&](const Ping& p) {
        const auto* info = ev.currentInfo();
        require(info != nullptr, "currentInfo available inside a handler");
        log.push_back("handler" + std::to_string(p.n) + (info->origin == Origin::Remote ? "R" : "L"));
    });
    ev.addObserver([&](const std::any& a, const EventInfo& i) {
        log.push_back("observer" + std::to_string(std::any_cast<const Ping&>(a).n) + "s" + std::to_string(i.source));
    });
    require(ev.currentInfo() == nullptr, "no current event outside dispatch");

    EventInfo remote; remote.origin = Origin::Remote; remote.source = 7; remote.seq = 9;
    require(ev.enqueueErased(std::any(Ping{1}), -1, remote), "erased enqueue accepted");
    ev.raise(Ping{2});
    EventInfo high; high.priority = Priority::High;
    ev.enqueueErased(std::any(Ping{3}), -1, high);
    require(ev.dispatchDue() == 3, "three events dispatched");
    // High first; then insertion order. Every handler runs before its observer.
    const std::vector<std::string> want{"handler3L", "observer3s0", "handler1R", "observer1s7", "handler2L", "observer2s0"};
    require(log == want, "handlers run before observers, priority then insertion order");
    require(ev.currentInfo() == nullptr, "current event cleared after dispatch");

    // admit filter: reject Local Ping, accept Remote
    ev.setAdmitFilter([](const std::type_index&, Origin o) { return o != Origin::Local; });
    ev.raise(Ping{4});
    require(ev.pending() == 0, "admit filter dropped a Local event");
    require(ev.enqueueErased(std::any(Ping{5}), -1, remote), "admit filter allowed Remote");
    ev.setAdmitFilter({});

    // discardIf removes only matching queued events
    ev.raise(Ping{6}); ev.raise(Ping{7});
    require(ev.discardIf([](const std::type_index&, const EventInfo&) { return true; }) == 3, "discardIf count");
    require(ev.pending() == 0, "queue empty after discard");
}

// ---------------------------------------------------------------- registry

EventTypeRegistry coreRegistry() { EventTypeRegistry r; registerCoreEvents(r); return r; }

void registryRoundTrip() {
    const auto r = coreRegistry();
    const InputEvent in{12, "move x\n100%", 0.1f};
    auto tokens = r.serialize(std::any(in));
    require(tokens.has_value(), "Input serializes");
    for (const auto& t : *tokens) require(t.find_first_of(" \t\r\n") == std::string::npos, "no whitespace inside a token");
    auto back = r.deserialize("Input", *tokens);
    require(back.has_value(), "Input deserializes");
    const auto& out = std::any_cast<const InputEvent&>(*back);
    require(out.playerId == 12 && out.action == in.action && out.value == in.value, "Input round-trip is exact");

    const DeathEvent death{0xFFFFFFFFFFULL, 3, "pit"};
    const auto d = std::any_cast<DeathEvent>(*r.deserialize("Death", *r.serialize(std::any(death))));
    require(d.entity == death.entity && d.killer == 3 && d.cause == "pit", "Death round-trip");
    const SpawnEvent sp{9, "enemy", -12.5f, 1e-3f};
    const auto s = std::any_cast<SpawnEvent>(*r.deserialize("Spawn", *r.serialize(std::any(sp))));
    require(s.entity == 9 && s.kind == "enemy" && s.x == -12.5f && s.y == 1e-3f, "Spawn round-trip");
    const auto c = std::any_cast<CollisionEvent>(*r.deserialize("Collision", *r.serialize(std::any(CollisionEvent{4, 5}))));
    require(c.a == 4 && c.b == 5, "Collision round-trip");

    require(!r.serialize(std::any(Ping{1})), "unregistered type does not serialize");
    require(!r.deserialize("Nope", {}), "unknown name rejected");
    require(!r.deserialize("Death", {"entity=abc"}), "malformed number rejected");
    require(!r.deserialize("Input", {"player=4294967297", "action=move_x", "value=1"}),
            "oversized player id cannot wrap into another valid player's id");
    require(!r.deserialize("Death", {"killer=1"}), "missing required field rejected");
    require(!r.deserialize("Death", {"entity=1", "cause=%4"}), "truncated percent escape rejected");
    require(!r.deserialize("Death", {"entity=1", "bogus"}), "token without '=' rejected");

    EventTypeRegistry dup; registerCoreEvents(dup);
    bool threw = false;
    try { registerCoreEvents(dup); } catch (const std::invalid_argument&) { threw = true; }
    require(threw, "duplicate registration rejected");

    require(r.find("Input")->route == Route::ToServer && r.find("Death")->route == Route::ToClients &&
            r.find("Collision")->route == Route::Local && r.find("StartRecording")->role == Role::Control,
            "routes and roles as documented");
}

// ---------------------------------------------------------------- wire

Message toMessage(const EventTypeRegistry& r, const std::any& e, std::uint32_t src, std::uint64_t seq) {
    Message m; m.type = net::msg::Event;
    m.fields = {std::to_string(src), std::to_string(seq), "123456", r.find(std::type_index(e.type()))->name};
    const auto tokens = r.serialize(e);   // keep the optional alive for the loop
    for (const auto& t : *tokens) m.fields.push_back(t);
    return m;
}

void wireCompatibility() {
    const auto r = coreRegistry();
    const Message m = toMessage(r, std::any(InputEvent{3, "jump up", 1.0f}), 3, 1);
    for (auto format : {net::WireFormat::Text, net::WireFormat::Binary}) {
        const auto bytes = net::encodeWire(m, format);
        require(bytes.rfind("EVENT", 0) == 0, "topic prefix is EVENT in both formats");
        const auto decoded = net::decodeWire(bytes);
        require(decoded && decoded->type == "EVENT" && decoded->fields == m.fields, "event survives the existing codec");
    }
}

// ---------------------------------------------------------------- bridge

struct Node {
    ManualClock clock; Timeline tl{clock, 1000}; EventManager ev{tl};
    std::vector<Message> sent; std::vector<std::string> handled;
    std::vector<Origin> origins;
    std::unique_ptr<NetworkEventBridge> bridge;
    Node(const EventTypeRegistry& r, NetworkEventBridge::Role role, std::uint32_t id) {
        bridge = std::make_unique<NetworkEventBridge>(ev, r, role,
            [this](const Message& m) { sent.push_back(m); }, [id] { return id; });
        ev.subscribe<DeathEvent>([this](const DeathEvent& d) { handled.push_back("death" + std::to_string(d.entity)); origins.push_back(ev.currentInfo()->origin); });
        ev.subscribe<InputEvent>([this](const InputEvent& i) { handled.push_back("input:" + i.action); origins.push_back(ev.currentInfo()->origin); });
    }
};

void bridgeRules() {
    const auto r = coreRegistry();
    Node server(r, NetworkEventBridge::Role::Server, 0);
    Node client(r, NetworkEventBridge::Role::Client, 5);

    // Server raises Death: handled locally, sent once, and a client handles it once.
    server.ev.raise(DeathEvent{42, 0, "pit"});
    server.ev.dispatchDue();
    require(server.sent.size() == 1 && server.handled == std::vector<std::string>{"death42"}, "server handled and sent Death");
    for (int i = 0; i < 3; ++i) client.bridge->receive(0, server.sent[0]);   // repeated publishes
    client.bridge->pump(); client.ev.dispatchDue();
    require(client.handled == std::vector<std::string>{"death42"}, "client handled the Death exactly once");
    require(client.origins[0] == Origin::Remote, "received event has Origin::Remote");
    require(client.bridge->stats().duplicates == 2, "duplicates counted");
    require(client.sent.empty(), "a received event is never sent back (no echo)");

    // Client raises Input: sent, server accepts as Remote with source = client id.
    client.ev.raise(InputEvent{5, "jump", 1});
    client.ev.dispatchDue();
    require(client.sent.size() == 1 && client.sent[0].fields[0] == "5", "client sent Input stamped with its id");
    server.bridge->receive(5, client.sent[0]);
    server.bridge->pump(); server.ev.dispatchDue();
    require(server.handled.back() == "input:jump" && server.origins.back() == Origin::Remote, "server handled client Input");
    require(server.sent.size() == 1, "server did not relay the Input");

    // Authority: a client must not announce a Death, and cannot speak as another client.
    Message forged = toMessage(r, std::any(DeathEvent{99, 0, "cheat"}), 5, 50);
    server.bridge->receive(5, forged);
    Message spoof = toMessage(r, std::any(InputEvent{6, "jump", 1}), 6, 51);
    server.bridge->receive(5, spoof);
    server.bridge->pump(); server.ev.dispatchDue();
    require(server.handled.size() == 2, "forged Death and spoofed source were not delivered");
    require(server.bridge->stats().rejected == 2, "both rejected");

    // Client refuses ToServer events from the network, and garbage.
    const auto handledBefore = client.handled.size();
    client.bridge->receive(0, toMessage(r, std::any(InputEvent{1, "x", 1}), 0, 7));
    client.bridge->receive(0, Message{"EVENT", {"0", "8", "1", "Death", "entity=zz"}, {}, {}});
    client.bridge->receive(0, Message{"EVENT", {"0"}, {}, {}});
    client.bridge->pump(); client.ev.dispatchDue();
    require(client.handled.size() == handledBefore && client.bridge->stats().rejected == 3,
            "wrong-route and malformed events rejected");

    // Disabled bridge sends nothing.
    client.bridge->setEnabled(false);
    client.ev.raise(InputEvent{5, "left", 1}); client.ev.dispatchDue();
    require(client.sent.size() == 1, "disabled bridge does not send");
}

void bridgeIsThreadSafe() {
    const auto r = coreRegistry();
    Node client(r, NetworkEventBridge::Role::Client, 5);
    std::thread t1([&] { for (int i = 1; i <= 200; ++i) client.bridge->receive(0, toMessage(r, std::any(DeathEvent{std::uint64_t(i), 0, ""}), 0, i)); });
    std::thread t2([&] { for (int i = 201; i <= 400; ++i) client.bridge->receive(0, toMessage(r, std::any(DeathEvent{std::uint64_t(i), 0, ""}), 0, i)); });
    for (int spin = 0; spin < 50; ++spin) { client.bridge->pump(); client.ev.dispatchDue(); }
    t1.join(); t2.join();
    client.bridge->pump(); client.ev.dispatchDue();
    require(client.handled.size() == 400, "all 400 events from two threads delivered once on the sim thread");
}

// An honest envelope (source == the connection) carrying somebody else's player id.
void inputPayloadIsBoundToItsSender() {
    const auto r = coreRegistry();
    Node server(r, NetworkEventBridge::Role::Server, 0);
    server.bridge->receive(5, toMessage(r, std::any(InputEvent{6, "jump", 1}), 5, 1));   // client 5 claims to be player 6
    server.bridge->receive(5, toMessage(r, std::any(InputEvent{5, "jump", 1}), 5, 2));   // client 5 speaks as itself
    server.bridge->pump(); server.ev.dispatchDue();
    require(server.handled == std::vector<std::string>{"input:jump"}, "only the honest Input was delivered");
    require(server.bridge->stats().unauthorized == 1 && server.bridge->stats().rejected == 1,
            "the impersonating payload was rejected by authorize()");
    require(server.origins.size() == 1 && server.ev.currentInfo() == nullptr, "no event escaped");
}

// ---------------------------------------------------------------- replay

// A tiny deterministic game: a player runs right, a pit kills it, it respawns.
// "right" and "deaths" live OUTSIDE the Scene, so they use a StateProvider.
struct MiniGame final : StateProvider {
    ManualClock clock; Timeline tl{clock, 1000}; EventManager ev{tl};
    EventTypeRegistry reg = coreRegistry();
    object::Scene scene; SceneStateProvider sceneState{scene};
    ReplayController replay{ev, reg};
    CollisionEventSystem collisions; InputEventSystem inputs{1};
    int right = 0, deaths = 0;
    std::vector<std::string> deathLog;
    std::vector<Message> sentToClients;
    NetworkEventBridge bridge{ev, reg, NetworkEventBridge::Role::Server,
                              [this](const Message& m) { sentToClients.push_back(m); }, [] { return 0u; }};

    MiniGame() {
        scene.create(1); scene.set(1, object::Transform{0, 500, 40, 40}); scene.set(1, object::Body{});
        scene.set(1, object::Collider{false}); scene.set(1, object::Renderable{});
        scene.create(2); scene.set(2, object::Transform{300, 500, 60, 40}); scene.set(2, object::Collider{true});
        replay.addStateProvider("scene", sceneState);
        replay.addStateProvider("game", *this);
        replay.setKeyframeInterval(30);
        replay.setPlaybackListener([this](bool playing) { bridge.setEnabled(!playing); });
        ev.subscribe<InputEvent>([this](const InputEvent& e) { if (e.action == "right") right = e.value > 0 ? 1 : 0; });
        ev.subscribe<CollisionEvent>([this](const CollisionEvent& c) {
            if (c.b == 2) ev.raise(DeathEvent{c.a, 0, "pit"});
        });
        ev.subscribe<DeathEvent>([this](const DeathEvent& d) {
            ++deaths; deathLog.push_back("death@" + std::to_string(int(scene.get<object::Transform>(d.entity).x)));
            ev.raise(SpawnEvent{d.entity, "player", 0, 500});
        });
        ev.subscribe<SpawnEvent>([this](const SpawnEvent& s) {
            auto& t = scene.get<object::Transform>(s.entity); t.x = s.x; t.y = s.y;
        });
    }
    std::vector<std::string> capture() override { return {std::to_string(right), std::to_string(deaths)}; }
    void restore(const std::vector<std::string>& l) override { right = std::stoi(l.at(0)); deaths = std::stoi(l.at(1)); }

    void simulate(float dt, std::int64_t) {
        scene.get<object::Transform>(1).x += 100.0f * right * dt;
        collisions.update(scene, ev);
    }
    // One render frame of the contract documented in ReplayController.hpp.
    void frame(int liveRight) {
        clock.advance(kFrameNs);
        bridge.pump();
        inputs.set(ev, "right", float(liveRight));
        replay.beginFrame(0.1f, tl.getTime());
        ReplayController::FrameInput f;
        while (replay.nextFrame(f)) { simulate(f.dt, f.timeUs); ev.dispatchDue(); }
    }
    template <class Control> void send(Control control) { ev.raise(control); ev.dispatchDue(); }
    float playerX() { return scene.get<object::Transform>(1).x; }
};

int script(int frame) { return (frame >= 50 && frame < 60) ? 0 : 1; }  // hold right, release for 10 frames

// Paused or slowed playback must still obey Resume / Stop with the documented loop.
void pausedPlaybackStillObeysControls() {
    MiniGame g;
    g.replay.setRestoreAfterPlayback(false);
    g.send(StartRecordingEvent{});
    for (int i = 0; i < 40; ++i) g.frame(1);     // runs right the whole time
    g.send(StopRecordingEvent{});
    g.send(StartPlaybackEvent{});
    require(g.replay.isPlaying(), "playback started");
    for (int i = 0; i < 5; ++i) g.frame(0);
    const float running = g.playerX();

    g.ev.raise(PlaybackControlEvent{1.0, true});          // raised, NOT dispatched by the test
    for (int i = 0; i < 3; ++i) g.frame(0);
    const float frozen = g.playerX();
    for (int i = 0; i < 5; ++i) g.frame(0);
    require(g.playerX() == frozen && frozen > running - 1.0f, "pause took effect and playback holds still");

    g.ev.raise(PlaybackControlEvent{1.0, false});         // Resume while paused
    for (int i = 0; i < 4; ++i) g.frame(0);
    require(g.playerX() > frozen, "Resume raised while paused was dispatched and playback moved on");

    g.ev.raise(PlaybackControlEvent{1.0, true});
    for (int i = 0; i < 2; ++i) g.frame(0);
    g.ev.raise(StopPlaybackEvent{});                      // Stop while paused
    g.frame(0);
    require(!g.replay.isPlaying(), "Stop raised while paused was dispatched and ended playback");
    const float afterStop = g.playerX();
    g.frame(1);
    require(g.playerX() != afterStop, "the live game continues straight after the Stop");

    // Slow motion: a frame that does not advance still dispatches controls.
    MiniGame h;
    h.replay.setRestoreAfterPlayback(false);
    h.send(StartRecordingEvent{});
    for (int i = 0; i < 40; ++i) h.frame(1);
    h.send(StopRecordingEvent{});
    h.send(StartPlaybackEvent{});
    h.send(PlaybackControlEvent{0.25, false});
    h.frame(0);
    h.ev.raise(StopPlaybackEvent{});
    h.frame(0);   // quarter speed: this outer frame does not advance
    require(!h.replay.isPlaying(), "Stop is not delayed until the next advancing frame in slow motion");
}

void replayReproducesTheRun() {
    MiniGame g;
    g.replay.setRestoreAfterPlayback(false);
    g.send(StartRecordingEvent{});
    require(g.replay.isRecording(), "StartRecordingEvent starts recording");
    for (int i = 0; i < 100; ++i) g.frame(script(i));
    g.send(StopRecordingEvent{});
    require(!g.replay.isRecording(), "StopRecordingEvent stops recording");

    const auto& rec = g.replay.recording();
    require(rec.frames.size() == 100 && rec.keyframes.size() == 3, "100 frames, keyframes at 30/60/90");
    require(g.deaths >= 2, "the scripted run produced several deaths");
    std::size_t causes = 0, effects = 0;
    for (const auto& e : rec.events) {
        require(e.name != "StartRecording" && e.name != "StopRecording", "control events are never recorded");
        (e.cause ? causes : effects)++;
    }
    require(causes == 3, "three input changes recorded as causes (press, release, press)");
    require(effects >= 3 * g.deaths - 1, "collision, death and spawn effects recorded for verification");
    const auto recordedDeaths = g.deathLog; const int recordedTotal = g.deaths; const float endX = g.playerX();
    const auto sentWhileRecording = g.sentToClients.size();
    require(sentWhileRecording == std::size_t(g.deaths) * 2, "bridge sent Death+Spawn while recording");

    // Playback: feed WRONG live input and extra forged inputs; they must be ignored.
    g.send(StartPlaybackEvent{});
    require(g.replay.isPlaying() && g.deaths == 0, "playback restored the initial state");
    int guard = 0;
    while (g.replay.isPlaying() && guard++ < 1000) {
        g.ev.raise(InputEvent{1, "right", 0});   // live input during playback
        g.frame(0);
    }
    const auto& rep = g.replay.lastReport();
    require(rep.ran && rep.completed && rep.framesPlayed == 100, "playback completed all 100 frames");
    require(rep.effectsMatch, "regenerated effects match the recording: " + rep.firstMismatch);
    require(g.deathLog.size() == recordedDeaths.size() * 2, "the replay raised exactly as many deaths as the recording");
    // the death log accumulated across both runs: the second half equals the first
    require(std::vector<std::string>(g.deathLog.begin() + recordedDeaths.size(), g.deathLog.end()) == recordedDeaths,
            "replayed deaths happened at the same positions in the same order");
    require(g.deaths == recordedTotal, "death counter ends where the recording ended");
    require(g.playerX() == endX, "final player position is identical");
    require(g.sentToClients.size() == sentWhileRecording, "nothing was sent to clients during playback");
    require(rep.keyframeDrifts == 0, "an undisturbed replay never needs keyframe repair");
}

void playbackRestoresLiveStateAndControls() {
    MiniGame g;
    g.send(StartRecordingEvent{});
    for (int i = 0; i < 20; ++i) g.frame(1);
    g.send(StopRecordingEvent{});

    for (int i = 0; i < 5; ++i) g.frame(1);            // live play continues after recording
    const float liveX = g.playerX(); const int liveDeaths = g.deaths;
    g.send(StartPlaybackEvent{});
    g.send(PlaybackControlEvent{2.0, false});
    for (int i = 0; i < 5; ++i) g.frame(0);
    require(g.replay.isPlaying(), "still playing after 5 frames of a 20-frame recording at 2x");
    g.send(PlaybackControlEvent{1.0, true});            // pause
    const float pausedX = g.playerX();
    for (int i = 0; i < 5; ++i) g.frame(0);
    require(g.playerX() == pausedX && g.replay.isPlaying(), "paused playback does not advance");
    g.send(PlaybackControlEvent{1.0, false});
    g.send(StopPlaybackEvent{});
    require(!g.replay.isPlaying(), "StopPlaybackEvent ends playback early");
    require(g.replay.lastReport().ran && !g.replay.lastReport().completed, "report says it stopped early");
    require(g.playerX() == liveX && g.deaths == liveDeaths, "live world restored after playback");
}

void speedControl() {
    MiniGame g;
    g.send(StartRecordingEvent{});
    for (int i = 0; i < 20; ++i) g.frame(1);
    g.send(StopRecordingEvent{});
    g.send(StartPlaybackEvent{});
    g.send(PlaybackControlEvent{2.0, false});
    for (int i = 0; i < 5; ++i) g.frame(0);
    g.send(StopPlaybackEvent{});
    require(g.replay.lastReport().framesPlayed == 10, "2x speed plays 10 simulation frames in 5 live frames");
}

void keyframeRepairsDrift() {
    MiniGame g;
    g.send(StartRecordingEvent{});
    for (int i = 0; i < 100; ++i) g.frame(script(i));
    g.send(StopRecordingEvent{});
    g.replay.setRestoreAfterPlayback(false);
    g.send(StartPlaybackEvent{});
    int frames = 0;
    while (g.replay.isPlaying() && frames++ < 1000) {
        if (frames == 45) g.scene.get<object::Renderable>(1).color = SDL_Color{1, 2, 3, 255};  // silent divergence
        g.frame(0);
    }
    require(g.replay.lastReport().keyframeDrifts == 1, "divergence detected at the next keyframe");
    require(g.replay.lastReport().effectsMatch, "repair kept the effects identical");
    require(g.scene.get<object::Renderable>(1).color.r != 1, "keyframe restored the diverged component");
}

void rollingWindowKeepsTheLastSecondsExactly() {
    MiniGame g;
    g.replay.setRollingWindow(50);
    g.replay.setRestoreAfterPlayback(false);
    g.send(StartRecordingEvent{});
    for (int i = 0; i < 200; ++i) g.frame(1);
    g.send(StopRecordingEvent{});
    const auto& rec = g.replay.recording();
    require(rec.frames.size() <= 50 + 30 && rec.frames.size() >= 50, "recording trimmed to the window (+ one keyframe interval)");
    for (const auto& e : rec.events) require(e.frame < rec.frames.size(), "event frames re-indexed into the window");
    const float endX = g.playerX(); const int endDeaths = g.deaths;
    g.send(StartPlaybackEvent{});
    int guard = 0;
    while (g.replay.isPlaying() && guard++ < 1000) g.frame(0);
    require(g.replay.lastReport().completed && g.replay.lastReport().effectsMatch,
            "trimmed recording replays with matching effects: " + g.replay.lastReport().firstMismatch);
    require(g.playerX() == endX && g.deaths == endDeaths, "trimmed replay ends in the recorded final state");
}

void sceneSnapshotRestoresDestroyedObjects() {
    object::Scene scene;
    scene.create(7); scene.set(7, object::Transform{1, 2, 3, 4}); scene.set(7, object::Body{5, 6, true});
    scene.set(7, object::MovementPath{0, 0, 10, 10, 777});
    SceneStateProvider p(scene);
    const auto snap = p.capture();
    scene.remove(7); scene.flushRemovals();
    scene.create(8); scene.set(8, object::Transform{9, 9, 9, 9});
    p.restore(snap);
    require(scene.contains(7) && !scene.contains(8), "destroyed object came back, new object removed");
    require(scene.get<object::Body>(7).gravity && scene.get<object::Body>(7).velocityY == 6, "components restored");
    require(scene.get<object::MovementPath>(7).periodUs == 777, "path restored");
    require(p.capture() == snap, "snapshot round-trips exactly");
}

void collisionAndInputHelpers() {
    ManualClock clock; Timeline tl(clock, 1000); EventManager ev(tl);
    object::Scene scene;
    scene.create(1); scene.set(1, object::Transform{0, 0, 10, 10}); scene.set(1, object::Collider{});
    scene.create(2); scene.set(2, object::Transform{5, 5, 10, 10}); scene.set(2, object::Collider{});
    scene.create(3); scene.set(3, object::Transform{500, 5, 10, 10}); scene.set(3, object::Collider{});
    int hits = 0; ev.subscribe<CollisionEvent>([&](const CollisionEvent&) { ++hits; });
    CollisionEventSystem sys;
    require(sys.update(scene, ev) == 1, "one new overlap raises one event");
    ev.dispatchDue();
    require(sys.update(scene, ev) == 0, "a continuing overlap raises nothing");
    scene.get<object::Transform>(2).x = 100;
    sys.update(scene, ev);
    scene.get<object::Transform>(2).x = 5;
    require(sys.update(scene, ev) == 1, "overlap raises again after separating");
    ev.dispatchDue(); require(hits == 2, "handler saw both collisions");

    InputEventSystem in(1); int inputs = 0;
    ev.subscribe<InputEvent>([&](const InputEvent&) { ++inputs; });
    in.set(ev, "jump", 1); in.set(ev, "jump", 1); in.set(ev, "jump", 0);
    ev.dispatchDue();
    require(inputs == 2, "input events only on change");
}

struct Test { const char* name; void (*run)(); };

} // namespace

int main() {
    const Test tests[] = {
        {"managerAdditions", managerAdditions}, {"registryRoundTrip", registryRoundTrip},
        {"wireCompatibility", wireCompatibility}, {"bridgeRules", bridgeRules},
        {"bridgeIsThreadSafe", bridgeIsThreadSafe}, {"replayReproducesTheRun", replayReproducesTheRun},
        {"playbackRestoresLiveStateAndControls", playbackRestoresLiveStateAndControls},
        {"speedControl", speedControl}, {"rollingWindowKeepsTheLastSecondsExactly", rollingWindowKeepsTheLastSecondsExactly}, {"keyframeRepairsDrift", keyframeRepairsDrift},
        {"sceneSnapshotRestoresDestroyedObjects", sceneSnapshotRestoresDestroyedObjects},
        {"collisionAndInputHelpers", collisionAndInputHelpers},
        {"inputPayloadIsBoundToItsSender", inputPayloadIsBoundToItsSender},
        {"pausedPlaybackStillObeysControls", pausedPlaybackStillObeysControls},
    };
    int failed = 0;
    for (const auto& t : tests) {
        std::cout << "RUN  " << t.name << std::endl;
        try { t.run(); std::cout << "PASS " << t.name << std::endl; }
        catch (const std::exception& e) { ++failed; std::cout << "FAIL " << t.name << ": " << e.what() << std::endl; }
    }
    return failed ? 1 : 0;
}
