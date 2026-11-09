#pragma once
#include "engine/HeadlessLoop.hpp"
#include "engine/net/Message.hpp"
#include "engine/net/Protocol.hpp"
#include "engine/net/WireCodec.hpp"
#include "engine/object/Scene.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace engine::net {

struct ServerConfig {
    ServerMode mode = ServerMode::ClientServer;
    std::string bindAddress = "*";
    Ports ports;
    int tickRateHz = 60;
    int64_t clientTimeoutMs = 3'000;
    std::vector<PlatformPath> platforms;  // server-owned (not used in LobbyOnly)
    bool verbose = true;
    WireFormat format = WireFormat::Text;
    std::string levelVersion;
    int replyDelayMs = 0; // Fault injection for latency experiments; default is no delay.
};

// Dedicated, headless game server (Project 2, Sections 2, 4, and 5).
//
// Threads:
//   join thread       REP on the join port: assigns ids, starts client threads
//   client threads    one per client, REP on that client's own port. A slow
//                     client only makes its own thread wait (Section 4), which
//                     gives ROUTER/DEALER-like behavior using plain REQ/REP.
//   caller's thread   run(): a HeadlessLoop that moves server-owned objects on
//                     the server's own timeline and publishes world snapshots.
//
// Modes:
//   ClientServer  snapshots contain players + platforms
//   PeerToPeer    snapshots contain platforms + the peer directory; peers
//                 exchange player data directly (Section 5, option 1)
//   LobbyOnly     snapshots contain only the peer directory; the server
//                 governs nothing (Section 5, option 2)
class GameServer {
public:
    // Optional game hook, called every tick on the simulation thread.
    // Receives the connected players (client-server and hybrid peer-to-peer
    // modes) and returns extra server-owned entities to publish (e.g. enemies
    // that react to players). Always runs on the same thread, so the game's
    // simulation state needs no locking.
    using SimulateFn = std::function<std::vector<EntityState>(
        float dt, int64_t serverTimeUs, const std::vector<EntityState>& players)>;

    explicit GameServer(ServerConfig config);
    ~GameServer();
    GameServer(const GameServer&) = delete;
    GameServer& operator=(const GameServer&) = delete;

    void setSimulation(SimulateFn simulate) { simulate_ = std::move(simulate); }

    // Milestone 4. Called on a client's server thread (NOT the simulation
    // thread) for every EVENT message that client sends. The handler must only
    // hand the message over, e.g. NetworkEventBridge::receive, which queues it
    // for the simulation thread. Set before run().
    using EventHandler = std::function<void(uint32_t clientId, const Message&)>;
    void setEventHandler(EventHandler handler) { eventHandler_ = std::move(handler); }
    // Thread-safe. Publishes an EVENT message to every client. Because a PUB
    // socket can drop messages, each event is re-published for about one second
    // and receivers drop the duplicates by (source, seq).
    void publishEvent(const Message& event);
    // Configure before run(); the simulation thread then owns this scene.
    object::Scene& scene() { return scene_; }

    // Blocks until stop(). stop() only sets flags, so it is safe to call from
    // another thread or a signal handler.
    void run();
    void stop() noexcept;

    std::size_t clientCount() const;

private:
    struct ClientRecord {
        uint32_t id = 0;
        std::string host;
        int channelPort = 0;
        int peerPort = 0;
        int timePort = 0;
        std::optional<EntityState> state;
        int64_t lastSeenMs = 0;
    };

    void joinLoop();
    void clientLoop(uint32_t id, int port, std::shared_ptr<std::promise<void>> bound);
    void tick(float dt, int64_t serverTimeUs);
    void removeClient(uint32_t id, const char* reason);
    std::vector<PeerInfo> directory(uint32_t excludeId = 0) const;
    int64_t realMs() { return loop_.realTimeline().getTime() / 1'000'000; }
    void log(const std::string& text) const;

    ServerConfig config_;
    SimulateFn simulate_;
    HeadlessLoop loop_;
    std::atomic<bool> running_{false};

    // Declared before any socket so it is destroyed after all of them.
    std::unique_ptr<struct ZmqContextHolder> zmq_;

    mutable std::mutex clientsMutex_;
    std::map<uint32_t, ClientRecord> clients_;
    uint32_t nextId_ = 1;
    std::set<object::ObjectId> reservedIds_; // Fixed before the join thread starts.

    std::mutex threadsMutex_;
    std::vector<std::thread> threads_;
    std::thread joinThread_;
    uint64_t tickCount_ = 0;
    object::Scene scene_;

    struct OutgoingEvent { std::string wire; int64_t firstMs = 0; int64_t lastMs = 0; int sends = 0; };
    EventHandler eventHandler_;
    std::mutex eventMutex_;
    std::vector<OutgoingEvent> eventOutbox_;
};

} // namespace engine::net
