// End-to-end tests: a real GameServer and real sessions talking over TCP on
// this machine. Each scenario uses its own ports. Takes ~20 seconds.
#include "engine/net/GameServer.hpp"
#include "engine/net/NetworkSession.hpp"
#include "engine/time/FrameTiming.hpp"
#include "engine/time/Timeline.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;
using namespace engine::net;
using engine::time::Timeline;

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Polls until `condition` holds or the timeout expires.
bool waitFor(const std::function<bool()>& condition, std::chrono::milliseconds timeout = 5000ms) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(20ms);
    }
    return condition();
}

Ports portsFrom(int base) {
    Ports ports;
    ports.join = base;
    ports.publish = base + 1;
    ports.clientBase = base + 100;
    ports.peerBase = base + 200;
    ports.timeBase = base + 300;
    return ports;
}

std::vector<PlatformPath> testPlatforms() {
    PlatformPath path;
    path.id = 1001;
    path.startX = 0.0f;
    path.endX = 600.0f;
    path.width = 100.0f;
    path.height = 20.0f;
    path.periodUs = 4'000'000;  // 300 px/s
    return {path};
}

// Runs a GameServer on a background thread for the lifetime of the object.
class ServerRunner {
public:
    ServerRunner(ServerMode mode, int basePort, GameServer::SimulateFn simulate = {}) {
        ServerConfig config;
        config.mode = mode;
        config.bindAddress = "127.0.0.1";
        config.ports = portsFrom(basePort);
        config.platforms = testPlatforms();
        config.clientTimeoutMs = 1'500;
        config.verbose = false;
        server_ = std::make_unique<GameServer>(config);
        if (simulate) server_->setSimulation(std::move(simulate));
        thread_ = std::thread([this] { server_->run(); });
    }
    ~ServerRunner() {
        server_->stop();
        thread_.join();
    }
    GameServer& server() { return *server_; }

private:
    std::unique_ptr<GameServer> server_;
    std::thread thread_;
};

// One simulated player: its own game timeline and network session.
struct TestPlayer {
    Timeline real{engine::time::systemClock()};
    Timeline game{real, engine::time::kGameTicAtNormalSpeed};
    std::unique_ptr<NetworkSession> session;

    TestPlayer(bool peer, int basePort, bool decentralized = false, int64_t skewUs = 0, bool sync = true) {
        SessionConfig config;
        config.ports = portsFrom(basePort);
        config.bindAddress = "127.0.0.1";
        config.remoteTimeoutMs = 1'500;
        config.decentralized = decentralized;
        config.platforms = testPlatforms();
        config.clockSkewUs = skewUs;
        config.clockSync = sync;
        session = peer ? makePeerSession(config) : makeClientSession(config);
        session->start(game);
    }
    ~TestPlayer() { session->stop(); }

    void moveTo(float x, float y) {
        EntityState state;
        state.x = x;
        state.y = y;
        state.width = 40.0f;
        state.height = 56.0f;
        session->setLocalState(state);
    }

    std::vector<EntityState> players() {
        std::vector<EntityState> result;
        for (const EntityState& e : session->remoteEntities()) {
            if (e.kind == EntityKind::Player) result.push_back(e);
        }
        return result;
    }

    std::vector<EntityState> platforms() {
        std::vector<EntityState> result;
        for (const EntityState& e : session->remoteEntities()) {
            if (e.kind == EntityKind::Platform) result.push_back(e);
        }
        return result;
    }

    bool sees(uint32_t id, float x) {
        for (const EntityState& e : players()) {
            if (e.id == id && std::fabs(e.x - x) < 0.01f) return true;
        }
        return false;
    }

    int sendRate() {
        const std::string status = session->statusText();
        const auto pos = status.find("sent ");
        return pos == std::string::npos ? -1 : std::atoi(status.c_str() + pos + 5);
    }
};

// ---------------------------------------------------------------- Section 2

void clientServerReplicatesThreeClients() {
    ServerRunner runner(ServerMode::ClientServer, 26000);
    TestPlayer a(false, 26000), b(false, 26000), c(false, 26000);
    a.moveTo(100, 50);
    b.moveTo(200, 50);
    c.moveTo(300, 50);

    expect(waitFor([&] { return a.session->isConnected() && b.session->isConnected() && c.session->isConnected(); }),
           "all three clients join");
    expect(waitFor([&] { return runner.server().clientCount() == 3; }), "server counts 3 clients");
    expect(waitFor([&] { return a.players().size() == 2 && b.players().size() == 2 && c.players().size() == 2; }),
           "every client sees the other two (not itself)");
    expect(waitFor([&] { return a.platforms().size() == 1; }), "server-owned platform replicated");

    // Movement on one client is reflected on the others.
    a.moveTo(777, 50);
    expect(waitFor([&] { return b.sees(a.session->localId(), 777) && c.sees(a.session->localId(), 777); }),
           "a's movement reaches b and c");
}

void lateJoinerAndLeaverAreHandled() {
    ServerRunner runner(ServerMode::ClientServer, 26400);
    auto a = std::make_unique<TestPlayer>(false, 26400);
    a->moveTo(10, 10);
    expect(waitFor([&] { return a->session->isConnected(); }), "a joins");

    TestPlayer late(false, 26400);  // started after the game is running
    late.moveTo(20, 20);
    expect(waitFor([&] { return late.players().size() == 1 && a->players().size() == 1; }),
           "a client started later appears for everyone");

    a.reset();  // closes cleanly with BYE
    expect(waitFor([&] { return late.players().empty(); }, 2000ms), "a leaving removes its character");
    expect(waitFor([&] { return runner.server().clientCount() == 1; }), "server drops the client");
}

// ---------------------------------------------------------------- paused clients

// A paused client sends nothing on its game-time schedule, but the server
// must still learn about changes (e.g. that it paused): heartbeats carry the
// state, and sendNow() pushes it immediately.
void pausedClientStateStillReachesOthers() {
    ServerRunner runner(ServerMode::ClientServer, 28800);
    TestPlayer paused(false, 28800), watcher(false, 28800);
    paused.moveTo(10, 10);
    watcher.moveTo(20, 20);
    expect(waitFor([&] { return watcher.sees(paused.session->localId(), 10); }), "initial state arrives");

    paused.game.pause();
    paused.moveTo(33, 10);  // a change made while game time is frozen
    expect(waitFor([&] { return watcher.sees(paused.session->localId(), 33); }, 1500ms),
           "heartbeats carry the paused client's latest state");

    paused.moveTo(44, 10);
    paused.session->sendNow();
    expect(waitFor([&] { return watcher.sees(paused.session->localId(), 44); }, 250ms),
           "sendNow() delivers it without waiting for a heartbeat");
    std::this_thread::sleep_for(1100ms);  // the rate covers the last second: let pre-pause sends age out
    expect(paused.sendRate() == 0, "neither counts toward the Section 4 send rate");
}

// ---------------------------------------------------------------- Section 4

void clientSpeedChangesOnlyItsOwnMessageRate() {
    ServerRunner runner(ServerMode::ClientServer, 26800);
    TestPlayer normal(false, 26800), fast(false, 26800), slow(false, 26800), paused(false, 26800);
    for (TestPlayer* p : {&normal, &fast, &slow, &paused}) p->moveTo(0, 0);
    fast.game.changeTic(engine::time::ticForScale(2.0));
    slow.game.changeTic(engine::time::ticForScale(0.5));
    paused.game.pause();

    expect(waitFor([&] { return runner.server().clientCount() == 4; }), "four clients join");
    std::this_thread::sleep_for(2500ms);  // let the per-second rates settle

    const int n = normal.sendRate(), f = fast.sendRate(), s = slow.sendRate(), p = paused.sendRate();
    std::cout << "    send rates (states/s): 1x=" << n << " 2x=" << f << " 0.5x=" << s << " paused=" << p << '\n';
    expect(n > 40, "normal client sends steadily");
    expect(f > n * 1.6 && f < n * 2.4, "2x client sends about twice as often");
    expect(s > n * 0.35 && s < n * 0.65, "0.5x client sends about half as often");
    expect(p == 0, "paused client sends no state");
    expect(runner.server().clientCount() == 4, "paused client stays connected through heartbeats");
    expect(normal.players().size() == 3, "all clients still visible to the normal client");
}

// ---------------------------------------------------------------- Section 5 option 1

// A server-owned object that reacts to players must work in hybrid mode too:
// the server's simulation receives the peers' states, but does not relay them.
void hybridServerSimulationSeesPlayersWithoutRelaying() {
    std::atomic<int> playersSeen{0};
    ServerRunner runner(ServerMode::PeerToPeer, 28400,
        [&](float, int64_t, const std::vector<EntityState>& players) {
            playersSeen = static_cast<int>(players.size());
            EntityState marker;  // a generic server-owned object
            marker.id = 9000;
            marker.kind = EntityKind::Object;
            marker.extra = "seen=" + std::to_string(players.size());
            return std::vector<EntityState>{marker};
        });
    TestPlayer a(true, 28400), b(true, 28400), c(true, 28400);
    a.moveTo(1, 1);
    b.moveTo(2, 2);
    c.moveTo(3, 3);

    expect(waitFor([&] { return playersSeen == 3; }), "server simulation receives all three peers");
    expect(waitFor([&] {
               for (const EntityState& e : a.session->remoteEntities()) {
                   if (e.kind == EntityKind::Object && e.extra == "seen=3") return true;
               }
               return false;
           }),
           "the server-owned object reaches peers");
    expect(waitFor([&] { return a.players().size() == 2; }), "a sees the other two peers");
    std::this_thread::sleep_for(300ms);
    expect(a.players().size() == 2, "players are not duplicated: the server does not relay them");
}

void hybridPeersExchangePlayersDirectly() {
    ServerRunner runner(ServerMode::PeerToPeer, 27200);
    TestPlayer a(true, 27200), b(true, 27200), c(true, 27200);
    a.moveTo(1, 1);
    b.moveTo(2, 2);
    c.moveTo(3, 3);

    expect(waitFor([&] { return a.players().size() == 2 && b.players().size() == 2 && c.players().size() == 2; }),
           "every peer sees the other two peers");
    expect(waitFor([&] { return a.platforms().size() == 1 && c.platforms().size() == 1; }),
           "platforms still come from the server");

    b.moveTo(555, 2);
    expect(waitFor([&] { return a.sees(b.session->localId(), 555) && c.sees(b.session->localId(), 555); }),
           "b's movement reaches the others peer to peer");

    // A peer that is paused from the start publishes almost nothing on its
    // game-time schedule; the real-time refresh must still make it visible.
    TestPlayer paused(true, 27200);
    paused.game.pause();
    paused.moveTo(42, 42);
    expect(waitFor([&] { return paused.session->isConnected(); }), "paused peer joins");
    expect(waitFor([&] { return a.sees(paused.session->localId(), 42) && c.sees(paused.session->localId(), 42); }),
           "a paused peer is still visible to peers that connected after it paused");
}

#ifdef ENGINE_DECENTRALIZED_P2P
// ---------------------------------------------------------------- Section 5 option 2

float platformGap(TestPlayer& first, TestPlayer& second) {
    const auto p1 = first.platforms();
    const auto p2 = second.platforms();
    if (p1.empty() || p2.empty()) return 1e9f;
    return std::fabs(p1.front().x - p2.front().x);
}

void decentralizedPeersAgreeOnPlatformsDespiteSkew() {
    ServerRunner runner(ServerMode::LobbyOnly, 27600);
    TestPlayer first(true, 27600, true);
    first.moveTo(1, 1);
    expect(waitFor([&] { return first.session->isConnected() && !first.platforms().empty(); }), "first peer starts the world");

    // Second peer's clock is 400 ms off. With sync it must still agree.
    TestPlayer second(true, 27600, true, 400'000, true);
    second.moveTo(2, 2);
    expect(waitFor([&] { return !second.platforms().empty(); }), "second peer computes platforms");
    expect(waitFor([&] { return first.players().size() == 1 && second.players().size() == 1; }),
           "peers see each other with no game server");

    float worst = 0.0f;
    for (int i = 0; i < 20; ++i) {
        worst = std::max(worst, platformGap(first, second));
        std::this_thread::sleep_for(50ms);
    }
    std::cout << "    synced platform gap: " << worst << " px (platform moves 300 px/s)\n";
    expect(worst < 5.0f, "synced peers place the platform in the same spot");
}

void unsyncedPeersVisiblyDisagree() {
    ServerRunner runner(ServerMode::LobbyOnly, 28000);
    TestPlayer first(true, 28000, true);
    expect(waitFor([&] { return !first.platforms().empty(); }), "first peer starts the world");
    std::this_thread::sleep_for(700ms);
    TestPlayer second(true, 28000, true, 0, /*sync=*/false);
    expect(waitFor([&] { return !second.platforms().empty(); }), "second peer runs its own clock");
    const float gap = platformGap(first, second);
    std::cout << "    unsynced platform gap: " << gap << " px\n";
    expect(gap > 50.0f, "without sync the peers disagree (this is what sync fixes)");
}
#endif

} // namespace

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests{
        {"S2: three clients replicate movement", clientServerReplicatesThreeClients},
        {"S2: late join and leave", lateJoinerAndLeaverAreHandled},
        {"S4: client speed changes only its own rate", clientSpeedChangesOnlyItsOwnMessageRate},
        {"S4: paused client's state still reaches others", pausedClientStateStillReachesOthers},
        {"S5.1: hybrid peers exchange players directly", hybridPeersExchangePlayersDirectly},
        {"S5.1: hybrid server simulation sees players", hybridServerSimulationSeesPlayersWithoutRelaying},
#ifdef ENGINE_DECENTRALIZED_P2P
        {"S5.2: synced decentralized peers agree", decentralizedPeersAgreeOnPlatformsDespiteSkew},
        {"S5.2: unsynced peers disagree", unsyncedPeersVisiblyDisagree},
#endif
    };
    int failures = 0;
    for (const auto& [name, test] : tests) {
        try {
            test();
            std::cout << "[PASS] " << name << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cout << "[FAIL] " << name << ": " << error.what() << '\n';
        }
    }
    std::cout << (tests.size() - failures) << "/" << tests.size() << " passed\n";
    return failures == 0 ? 0 : 1;
}
