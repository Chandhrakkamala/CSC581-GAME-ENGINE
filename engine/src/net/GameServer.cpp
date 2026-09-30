#include "engine/net/GameServer.hpp"
#include "ZmqHelpers.hpp"

#include <future>
#include <iostream>

namespace engine::net {

struct ZmqContextHolder {
    zmq::context_t context{1};
    std::optional<zmq::socket_t> publisher;  // used only on the run() thread
};

namespace {
constexpr int kPollMs = 100;  // how often blocked threads check for shutdown
}

GameServer::GameServer(ServerConfig config)
    : config_(std::move(config)),
      loop_(config_.tickRateHz),
      zmq_(std::make_unique<ZmqContextHolder>()) {}

GameServer::~GameServer() {
    stop();
    std::lock_guard<std::mutex> lock(threadsMutex_);
    for (std::thread& t : threads_) {
        if (t.joinable()) t.join();
    }
}

void GameServer::stop() noexcept {
    running_ = false;
    loop_.stop();
}

std::size_t GameServer::clientCount() const {
    std::lock_guard<std::mutex> lock(clientsMutex_);
    return clients_.size();
}

void GameServer::log(const std::string& text) const {
    if (config_.verbose) std::cout << "[server] " << text << std::endl;
}

// ---------------------------------------------------------------- run

void GameServer::run() {
    running_ = true;
    zmq_->publisher.emplace(detail::makeSocket(zmq_->context, zmq::socket_type::pub));
    zmq_->publisher->bind(endpoint(config_.bindAddress, config_.ports.publish));

    {
        std::lock_guard<std::mutex> lock(threadsMutex_);
        threads_.emplace_back(&GameServer::joinLoop, this);
    }

    log(std::string("Listening: join ") + std::to_string(config_.ports.join) + ", publish " +
        std::to_string(config_.ports.publish) + ", mode " + modeName(config_.mode));

    // The simulation loop runs on this thread, on the server's own timeline.
    loop_.run([this](float dt, int64_t serverTimeUs) { tick(dt, serverTimeUs); });

    running_ = false;
    {
        std::lock_guard<std::mutex> lock(threadsMutex_);
        for (std::thread& t : threads_) {
            if (t.joinable()) t.join();
        }
        threads_.clear();
    }
    zmq_->publisher.reset();
    log("Stopped.");
}

// ---------------------------------------------------------------- join thread

void GameServer::joinLoop() {
    try {
        zmq::socket_t rep = detail::makeSocket(zmq_->context, zmq::socket_type::rep);
        rep.bind(endpoint(config_.bindAddress, config_.ports.join));

        while (running_) {
            const auto text = detail::recvText(rep, kPollMs);
            if (!text) continue;

            const auto request = decode(*text);
            if (!request || request->type != msg::Join) {
                detail::sendText(rep, "ERROR expected JOIN");
                continue;
            }

            // Joins are handled one at a time on this thread, so every new
            // client sees a consistent directory (and in decentralized mode,
            // exactly one peer can ever be "first").
            ClientRecord record;
            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                record.id = nextId_++;
                record.host = request->field(0, "localhost");
                record.channelPort = config_.ports.clientBase + static_cast<int>(record.id);
                record.peerPort = config_.ports.peerBase + static_cast<int>(record.id);
                record.timePort = config_.ports.timeBase + static_cast<int>(record.id);
                record.lastSeenMs = realMs();
                clients_[record.id] = record;
            }

            // Start the client's thread and wait until its port is actually
            // open before replying. Otherwise the client may connect too early;
            // on Windows a refused local connection takes ~2 s to fail, which
            // would lose the client's first message.
            auto bound = std::make_shared<std::promise<void>>();
            std::future<void> ready = bound->get_future();
            {
                std::lock_guard<std::mutex> lock(threadsMutex_);
                threads_.emplace_back(&GameServer::clientLoop, this, record.id, record.channelPort, bound);
            }
            ready.wait_for(std::chrono::seconds(2));

            Message welcome;
            welcome.type = msg::Welcome;
            welcome.fields = {std::to_string(record.id), std::to_string(record.channelPort),
                              std::to_string(record.peerPort), std::to_string(record.timePort),
                              modeName(config_.mode)};
            if (config_.mode != ServerMode::ClientServer) welcome.peers = directory(record.id);
            detail::sendText(rep, encode(welcome));

            log("Client #" + std::to_string(record.id) + " joined (" + std::to_string(clientCount()) +
                " connected)");
        }
    } catch (const std::exception& error) {
        std::cerr << "[server] Join thread error: " << error.what() << '\n';
        stop();
    }
}

// ---------------------------------------------------------------- client threads

// One thread per client (Section 4). The REP socket here only ever waits for
// this one client, so however fast or slow it runs, no other client and not
// the simulation loop are ever held up by it.
void GameServer::clientLoop(uint32_t id, int port, std::shared_ptr<std::promise<void>> bound) {
    try {
        zmq::socket_t rep = detail::makeSocket(zmq_->context, zmq::socket_type::rep);
        try {
            rep.bind(endpoint(config_.bindAddress, port));
        } catch (...) {
            bound->set_value();
            throw;
        }
        bound->set_value();  // port is open: the join thread may now reply

        while (running_) {
            const auto text = detail::recvText(rep, kPollMs);

            if (!text) {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                const auto it = clients_.find(id);
                if (it == clients_.end()) return;
                if (realMs() - it->second.lastSeenMs <= config_.clientTimeoutMs) continue;
            }
            if (!text) {
                removeClient(id, "timed out");
                return;
            }

            const auto request = decode(*text);
            const std::string okReply =
                std::string(msg::Ok) + " " + std::to_string(loop_.gameTimeline().getTime());

            // A message from a different id means a stale client (e.g. one
            // that outlived a server restart) reached this port: make it rejoin.
            if (!request || request->fieldInt(0) != static_cast<int64_t>(id)) {
                detail::sendText(rep, msg::Unknown);
                continue;
            }

            if (request->type == msg::Bye) {
                detail::sendText(rep, okReply);
                removeClient(id, "left");
                return;
            }

            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                const auto it = clients_.find(id);
                if (it == clients_.end()) {
                    detail::sendText(rep, msg::Unknown);
                    return;
                }
                it->second.lastSeenMs = realMs();
                if (request->type == msg::State && !request->entities.empty()) {
                    EntityState state = request->entities.front();
                    state.id = id;
                    state.kind = EntityKind::Player;
                    it->second.state = std::move(state);
                }
            }
            detail::sendText(rep, okReply);
        }
    } catch (const std::exception& error) {
        std::cerr << "[server] Client #" << id << " thread error: " << error.what() << '\n';
        removeClient(id, "errored");
    }
}

void GameServer::removeClient(uint32_t id, const char* reason) {
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        removed = clients_.erase(id) > 0;
    }
    if (removed) {
        log("Client #" + std::to_string(id) + " " + reason + " (" + std::to_string(clientCount()) +
            " connected)");
    }
}

std::vector<PeerInfo> GameServer::directory(uint32_t excludeId) const {
    std::vector<PeerInfo> peers;
    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (const auto& [id, client] : clients_) {
        if (id == excludeId) continue;
        peers.push_back(PeerInfo{id, client.host, client.peerPort, client.timePort});
    }
    return peers;
}

// ---------------------------------------------------------------- simulation

void GameServer::tick(float dt, int64_t serverTimeUs) {
    if (!running_) {
        loop_.stop();
        return;
    }

    Message world;
    world.type = msg::World;
    world.fields = {std::to_string(serverTimeUs), std::to_string(++tickCount_), modeName(config_.mode)};

    // Players are known in client-server AND hybrid mode (peers also send
    // their state to the server), so server-owned objects can react to them
    // in both. They are only relayed to everyone in client-server mode; in
    // hybrid mode peers already exchange players directly.
    std::vector<EntityState> players;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (const auto& [id, client] : clients_) {
            if (client.state) players.push_back(*client.state);
        }
    }

    if (config_.mode != ServerMode::LobbyOnly) {
        // Server-owned objects follow the SERVER's timeline, so they are in the
        // same place for every client no matter how fast any client runs.
        world.entities = platformStatesAt(config_.platforms, serverTimeUs);
        if (simulate_) {
            std::vector<EntityState> extra = simulate_(dt, serverTimeUs, players);
            world.entities.insert(world.entities.end(), extra.begin(), extra.end());
        }
    }

    if (config_.mode == ServerMode::ClientServer) {
        world.entities.insert(world.entities.end(), players.begin(), players.end());
    } else {
        world.peers = directory();
    }

    detail::sendText(*zmq_->publisher, encode(world), zmq::send_flags::dontwait);
}

} // namespace engine::net
