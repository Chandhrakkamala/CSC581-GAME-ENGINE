// Milestone 4, networked events end to end: a real GameServer and two real
// ClientSessions over localhost TCP, each side with its own EventManager and
// NetworkEventBridge.
#include "engine/event/CoreEvents.hpp"
#include "engine/net/GameServer.hpp"
#include "engine/net/NetworkEventBridge.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/time/FrameTiming.hpp"

#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <thread>

using namespace engine;
using namespace engine::event;
using namespace engine::net;
using namespace std::chrono_literals;

namespace {

void require(bool ok, const std::string& why) { if (!ok) throw std::runtime_error(why); }
template<class F> bool waitFor(F condition, std::chrono::milliseconds timeout = 5000ms) {
    const auto end = std::chrono::steady_clock::now() + timeout;
    do { if (condition()) return true; std::this_thread::sleep_for(5ms); } while (std::chrono::steady_clock::now() < end);
    return condition();
}

// Everything on the server's simulation thread is touched only from inside the
// simulation callback; the test thread talks to it through atomics and a mutex.
struct ServerSide {
    time::Timeline real{time::systemClock()};
    EventManager ev{real};
    EventTypeRegistry reg;
    std::unique_ptr<NetworkEventBridge> bridge;
    GameServer server;
    std::thread thread;
    std::atomic<int> raiseDeath{0}, raiseSpawn{0};
    std::mutex m;
    std::vector<std::string> inputs;                // "<source>:<action>:<origin>"
    std::atomic<int> deathsHandled{0};

    static ServerConfig config(WireFormat format, int base) {
        ServerConfig c; c.format = format; c.bindAddress = "127.0.0.1"; c.verbose = false;
        c.ports = {base, base + 1, base + 100, base + 200, base + 300};
        c.levelVersion = "test-m4"; c.clientTimeoutMs = 2000;
        return c;
    }
    ServerSide(WireFormat format, int base) : server(config(format, base)) {
        registerCoreEvents(reg);
        bridge = std::make_unique<NetworkEventBridge>(ev, reg, NetworkEventBridge::Role::Server,
            [this](const Message& m) { server.publishEvent(m); }, [] { return 0u; });
        ev.subscribe<InputEvent>([this](const InputEvent& e) {
            std::lock_guard<std::mutex> lock(m);
            const auto* info = ev.currentInfo();
            inputs.push_back(std::to_string(info->source) + ":" + e.action + ":" +
                             (info->origin == Origin::Remote ? "remote" : "local"));
        });
        ev.subscribe<DeathEvent>([this](const DeathEvent&) { ++deathsHandled; });
        server.setEventHandler([this](std::uint32_t id, const Message& m) { bridge->receive(id, m); });
        server.setSimulation([this](float, std::int64_t, const std::vector<EntityState>&) {
            bridge->pump();                                         // network -> manager
            if (raiseDeath.exchange(0)) ev.raise(DeathEvent{77, 0, "pit"});
            if (raiseSpawn.exchange(0)) ev.raise(SpawnEvent{78, "player", 10.5f, 20.0f});
            ev.dispatchDue();                                       // handlers, then the bridge sends
            return std::vector<EntityState>{};
        });
        thread = std::thread([this] { server.run(); });
    }
    ~ServerSide() { server.stop(); thread.join(); }
};

struct ClientSide {
    time::Timeline real{time::systemClock()};
    time::Timeline game{real, time::kGameTicAtNormalSpeed};
    EventManager ev{game};
    EventTypeRegistry reg;
    std::unique_ptr<NetworkSession> session;
    std::unique_ptr<NetworkEventBridge> bridge;
    std::vector<std::string> log;                   // "death:<entity>:<origin>:<source>", "spawn:..."
    ClientSide(WireFormat format, int base) {
        registerCoreEvents(reg);
        SessionConfig c; c.format = format; c.bindAddress = "127.0.0.1"; c.levelVersion = "test-m4";
        c.ports = {base, base + 1, base + 100, base + 200, base + 300};
        session = makeClientSession(c);
        bridge = std::make_unique<NetworkEventBridge>(ev, reg, NetworkEventBridge::Role::Client,
            [this](const Message& m) { session->sendEvent(m); }, [this] { return session->localId(); });
        ev.subscribe<DeathEvent>([this](const DeathEvent& d) {
            const auto* i = ev.currentInfo();
            log.push_back("death:" + std::to_string(d.entity) + ":" + d.cause + ":" +
                          (i->origin == Origin::Remote ? "remote" : "local") + ":" + std::to_string(i->source));
        });
        ev.subscribe<SpawnEvent>([this](const SpawnEvent& s) {
            log.push_back("spawn:" + std::to_string(s.entity) + ":" + s.kind + ":" + std::to_string(s.x) + ":" + std::to_string(s.y));
        });
        session->start(game);
    }
    ~ClientSide() { session->stop(); }
    // The per-frame pump a game loop would do.
    void frame() {
        for (const auto& m : session->drainEvents()) bridge->receive(0, m);
        bridge->pump();
        ev.dispatchDue();
    }
};

void scenario(WireFormat format, int base) {
    ServerSide server(format, base);
    ClientSide one(format, base), two(format, base);
    require(waitFor([&] { return one.session->isConnected() && two.session->isConnected(); }), "both clients joined");
    const auto id1 = one.session->localId(), id2 = two.session->localId();

    // Client -> server: Input.
    one.ev.raise(InputEvent{id1, "jump", 1.0f});
    one.frame();
    require(waitFor([&] { std::lock_guard<std::mutex> l(server.m); return !server.inputs.empty(); }), "server received the client's Input");
    {
        std::lock_guard<std::mutex> l(server.m);
        require(server.inputs.size() == 1 && server.inputs[0] == std::to_string(id1) + ":jump:remote",
                "server handled Input as Remote, source = client id");
    }

    // Server -> clients: Death, then Spawn. Both clients handle each exactly once.
    server.raiseDeath = 1;
    require(waitFor([&] { one.frame(); two.frame(); return !one.log.empty() && !two.log.empty(); }), "clients received the Death");
    server.raiseSpawn = 1;
    require(waitFor([&] { one.frame(); two.frame(); return one.log.size() >= 2 && two.log.size() >= 2; }), "clients received the Spawn");
    require(server.deathsHandled == 1, "server handled its own Death once");

    // The server re-publishes for about a second: keep pumping and prove no duplicates get through.
    const auto end = std::chrono::steady_clock::now() + 1500ms;
    while (std::chrono::steady_clock::now() < end) { one.frame(); two.frame(); std::this_thread::sleep_for(5ms); }
    for (auto* c : {&one, &two}) {
        require(c->log.size() == 2, "exactly one Death and one Spawn per client despite repeated publishing");
        require(c->log[0] == "death:77:pit:remote:0", "Death payload, Remote origin and server source intact");
        require(c->log[1].rfind("spawn:78:player:10.5", 0) == 0, "Spawn payload intact");
    }
    require(one.bridge->stats().duplicates > 0, "the repeats were really delivered and then dropped as duplicates");

    // Authority: a client cannot announce a Death, even by bypassing its own bridge.
    one.ev.raise(DeathEvent{id2, id1, "cheat"});                      // client bridge refuses to send ToClients events
    one.frame();
    Message forged; forged.type = msg::Event;
    forged.fields = {std::to_string(id1), "9999", "1", "Death", "entity=" + std::to_string(id2), "killer=1", "cause=cheat"};
    one.session->sendEvent(forged);                                    // goes out on the wire; the server must refuse
    require(waitFor([&] { return server.bridge->stats().rejected >= 1; }), "server rejected the forged Death");
    for (int i = 0; i < 60; ++i) { two.frame(); std::this_thread::sleep_for(5ms); }
    require(two.log.size() == 2, "the forged Death never reached the other client");
    require(server.deathsHandled == 1, "the forged Death never ran on the server");
    require(one.bridge->stats().sent == 1, "client bridge only ever sent the Input");
}

} // namespace

int main() {
    int failed = 0;
    const struct { const char* name; WireFormat format; int base; } runs[] = {
        {"text wire format", WireFormat::Text, 7300}, {"binary wire format", WireFormat::Binary, 7700},
    };
    for (const auto& run : runs) {
        std::cout << "RUN  " << run.name << std::endl;
        try { scenario(run.format, run.base); std::cout << "PASS " << run.name << std::endl; }
        catch (const std::exception& e) { ++failed; std::cout << "FAIL " << run.name << ": " << e.what() << std::endl; }
    }
    return failed ? 1 : 0;
}
