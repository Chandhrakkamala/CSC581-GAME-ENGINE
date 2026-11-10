#include "RelicRunNetwork.hpp"
#include "RelicRunNetworkConfig.hpp"
#include "RelicRunReplay.hpp"
#include "engine/net/GameServer.hpp"
#include "engine/net/NetworkSession.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <iostream>
#include <mutex>
#include <random>
#include <stdexcept>
#include <thread>

using namespace raghav_game;
using namespace engine::net;
using namespace engine::event;
using namespace engine::object;
using namespace std::chrono_literals;

namespace {
void require(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

struct Server {
    ServerConfig config;
    GameServer server;
    RelicRunGateAuthority gate;
    std::exception_ptr failure;
    std::atomic<bool> failed{false};
    std::thread thread;

    static ServerConfig configure(WireFormat format, int delay) {
        ServerConfig c;
        // Each test process gets a private port range; run these scenarios
        // sequentially. Startup failures propagate instead of hanging a wait.
        const int base = 20000 + static_cast<int>(std::random_device{}() % 20000);
        c.ports = {base, base + 1, base + 10, base + 20, base + 30};
        c.bindAddress = "127.0.0.1";
        c.verbose = false;
        c.format = format;
        c.levelVersion = kLevelVersion;
        c.replyDelayMs = delay;
        return c;
    }

    explicit Server(WireFormat format, int delay = 0)
        : config(configure(format, delay)), server(config),
          gate([this](const Message& m) { server.publishEvent(m); }) {
        server.setEventHandler([this](uint32_t id, const Message& m) { gate.receive(id, m); });
        server.setSimulation([this](float, int64_t, const auto& players) {
            return std::vector<EntityState>{gate.tick(players)};
        });
        thread = std::thread([this] {
            try {
                server.run();
            } catch (...) {
                failure = std::current_exception();
                failed = true;
            }
        });
    }

    ~Server() {
        server.stop();
        if (thread.joinable()) {
            thread.join();
        }
    }

    void check() {
        if (failed.load()) {
            std::rethrow_exception(failure);
        }
    }
};

template <class F> void wait(Server& server, F ready, const char* why) {
    const auto deadline = std::chrono::steady_clock::now() + 6s;
    do {
        server.check();
        if (ready()) {
            return;
        }
        std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error(why);
}

struct Client {
    engine::time::Timeline time{engine::time::systemClock(), 1000};
    RelicRunWorld world{true, &time};
    std::unique_ptr<NetworkSession> session;
    std::size_t sent = 0;
    RelicRunNetwork network;

    explicit Client(const ServerConfig& server)
        : session(makeClientSession([&] {
              SessionConfig c;
              c.ports = server.ports;
              c.bindAddress = "127.0.0.1";
              c.levelVersion = kLevelVersion;
              c.format = server.format;
              return c;
          }())),
          network(world, time, [this](const Message& m) {
              ++sent;
              session->sendEvent(m);
          }) {
        session->start(time);
    }

    ~Client() { session->stop(); }

    bool joined() {
        if (!session->isConnected()) {
            return false;
        }
        world.assignPlayer(session->localId());
        network.assignPlayer(session->localId());
        return true;
    }

    void publish() {
        session->setLocalState(toState(world.player(), session->localId(), EntityKind::Player));
        session->sendNow();
    }

    void receive(bool baseline = false) {
        for (const auto& m : session->drainEvents()) {
            network.receive(m);
        }
        if (baseline) {
            for (const auto& s : session->remoteEntities()) {
                network.applyBaseline(s);
            }
        }
        network.pump();
    }
};

void authorityRejectsInvalidRequests() {
    std::vector<Message> accepted;
    RelicRunGateAuthority authority([&](const Message& m) { accepted.push_back(m); });
    auto request = [](uint32_t source, uint32_t actor, uint32_t target, uint64_t seq) {
        return Message{msg::Event,
                       {std::to_string(source), std::to_string(seq), "0", "RelicRun.SwitchRequest",
                        "actor=" + std::to_string(actor), "target=" + std::to_string(target)},
                       {},
                       {}};
    };
    EntityState p;
    p.id = 7;
    p.kind = EntityKind::Player;
    p.x = 100;
    p.y = 916;
    p.width = 48;
    p.height = 64;
    authority.receive(7, request(7, 7, kSwitchNetworkId, 1));
    authority.tick({p});
    require(accepted.empty() && authority.revision() == 0,
            "a remote player cannot activate switch from afar");
    p.x = 2525;
    authority.receive(7, request(7, 8, kSwitchNetworkId, 2));
    authority.receive(7, request(7, 7, 0, 3));
    authority.tick({p});
    require(accepted.empty(), "spoofed actor and invalid switch rejected");
    authority.receive(7, request(7, 7, kSwitchNetworkId, 4));
    authority.receive(7, request(7, 7, kSwitchNetworkId, 5));
    authority.tick({p});
    require(accepted.size() == 1 && authority.revision() == 1, "valid contact opens gate once");
    authority.receive(7, request(7, 7, kSwitchNetworkId, 4));
    authority.receive(7, request(7, 7, kSwitchNetworkId, 6));
    authority.tick({p});
    require(accepted.size() == 1, "duplicate and retried requests do not reopen gate");
}

void scenario(WireFormat format) {
    Server server(format);
    Client a(server.config), b(server.config);
    wait(server, [&] { return a.joined() && b.joined(); }, "two clients did not join");
    b.publish();
    a.world.scene().get<Transform>(kLocalPlayer) = {2525, 916, 48, 64};
    a.publish();
    a.world.step(.01f, {}, 0, true);
    a.network.pump();
    require(!a.world.gateOpen(), "touch sends request without optimistic gate mutation");
    wait(
        server,
        [&] {
            a.receive();
            return a.world.gateOpen();
        },
        "accepted switch event did not return to actor");
    require(a.sent > 0, "real outbound observer detects the switch request");
    // B has received no accepted events/baselines yet. Player state replication
    // by itself cannot open its bridge, and falling into the pit still resets it.
    require(!b.world.gateOpen(), "another player stays closed until accepted state is handled");
    b.world.scene().get<Transform>(kLocalPlayer) = {2200, 880, 48, 64};
    bool fell = false;
    for (int i = 0; i < 120 && !fell; ++i) {
        fell = b.world.step(1.0f / 120, {}, 0, true);
    }
    require(fell, "closed bridge does not support the second player");
    wait(
        server,
        [&] {
            b.receive();
            return b.world.gateOpen();
        },
        "accepted event never reached second client");
    b.world.scene().get<Transform>(kLocalPlayer) = {2200, 880, 48, 64};
    b.world.scene().get<Body>(kLocalPlayer) = {0, 0, true};
    for (int i = 0; i < 60; ++i) {
        require(!b.world.step(1.0f / 120, {}, 0, true), "opened bridge must prevent pit death");
    }
    require(b.world.support() == kBridge && std::abs(b.world.player().y - 916) < .05f,
            "remote event changes second client's collision outcome");

    Client late(server.config);
    wait(server, [&] { return late.joined(); }, "late client did not join");
    // Deliberately discard every event: persistent state alone must reconstruct
    // the accepted gate through the same game event handler.
    wait(
        server,
        [&] {
            late.session->drainEvents();
            for (const auto& state : late.session->remoteEntities()) {
                late.network.applyBaseline(state);
            }
            late.network.pump();
            return late.world.gateOpen();
        },
        "late join baseline did not recover open gate");
    EntityState old;
    old.id = kGateNetworkId;
    old.kind = EntityKind::Object;
    old.extra = "revision=0";
    late.network.applyBaseline(old);
    late.network.pump();
    require(late.world.gateOpen(), "older baseline cannot undo accepted gate");

    engine::time::ManualClock replayClock;
    engine::time::Timeline replayTime(replayClock, 1000);
    RelicRunReplay replay(replayTime);
    replay.controls().raise(StartRecordingEvent{});
    replay.update(a.world);
    replayClock.advance(10'000'000);
    a.world.step(.01f, {1, false, false}, 0, true);
    replay.captureFrame(a.world);
    replay.controls().raise(StopRecordingEvent{});
    replay.update(a.world);
    const auto sent = a.sent;
    const auto live = a.world.player();
    replay.controls().raise(StartPlaybackEvent{});
    replay.update(a.world);
    replayClock.advance(10'000'000);
    replay.update(a.world);
    a.network.pump();
    require(a.sent == sent, "historical replay sends no network events");
    require(a.world.player().x == live.x,
            "historical replay never overwrites publishable player position");
}

void delayedStateTrafficDoesNotStarveEvents() {
    Server server(WireFormat::Text, 40); // RTT exceeds the 16 ms state interval
    Client client(server.config);
    wait(server, [&] { return client.joined(); }, "delayed client did not join");
    client.world.scene().get<Transform>(kLocalPlayer) = {2525, 916, 48, 64};
    client.publish();
    client.world.step(.01f, {}, 0, true);
    client.network.pump();
    wait(
        server,
        [&] {
            client.receive();
            return client.world.gateOpen();
        },
        "due state traffic starved the switch event on a delayed connection");
}
} // namespace

int main() {
    try {
        authorityRejectsInvalidRequests();
        scenario(WireFormat::Text);
        scenario(WireFormat::Binary);
        delayedStateTrafficDoesNotStarveEvents();
        std::cout << "Real-client switch authority, remote collision, late-join recovery and "
                     "replay isolation passed (text + binary)\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
