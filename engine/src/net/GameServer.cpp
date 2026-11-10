#include "engine/net/GameServer.hpp"
#include "ZmqHelpers.hpp"
#include "engine/net/SceneReplication.hpp"

#include <future>
#include <iostream>
#include <set>
#include <algorithm>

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
    if (joinThread_.joinable()) joinThread_.join();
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

void GameServer::publishEvent(const Message& event) {
    OutgoingEvent out;
    out.wire = encodeWire(event, config_.format);
    std::lock_guard<std::mutex> lock(eventMutex_);
    if (eventOutbox_.size() < 1024) eventOutbox_.push_back(std::move(out));
}

// ---------------------------------------------------------------- run

void GameServer::run() {
    running_ = true;
    for (const auto& path:config_.platforms) {
        applyReplica(scene_,path.stateAt(0));
        scene_.set(path.id,object::MovementPath{path.startX,path.startY,path.endX,path.endY,path.periodUs});
    }
    for (auto id : scene_.view<>()) reservedIds_.insert(id);
    zmq_->publisher.emplace(detail::makeSocket(zmq_->context, zmq::socket_type::pub));
    zmq_->publisher->bind(endpoint(config_.bindAddress, config_.ports.publish));

    joinThread_=std::thread(&GameServer::joinLoop,this);

    log(std::string("Listening: join ") + std::to_string(config_.ports.join) + ", publish " +
        std::to_string(config_.ports.publish) + ", mode " + modeName(config_.mode));

    // The simulation loop runs on this thread, on the server's own timeline.
    loop_.run([this](float dt, int64_t serverTimeUs) { tick(dt, serverTimeUs); });

    running_ = false;
    if (joinThread_.joinable()) joinThread_.join();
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

            const auto request = decodeWire(*text);
            if (!request || request->type != msg::Join) {
                detail::sendText(rep, "ERROR expected JOIN");
                continue;
            }
            if (request->field(1,"text")!=formatName(config_.format) || request->field(2)!=config_.levelVersion) {
                detail::sendText(rep,"ERROR codec-or-level-mismatch");
                continue;
            }

            // Joins are handled one at a time on this thread, so every new
            // client sees a consistent directory (and in decentralized mode,
            // exactly one peer can ever be "first").
            ClientRecord record;
            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                const int slots=std::min({std::abs(config_.ports.peerBase-config_.ports.clientBase),
                                         std::abs(config_.ports.timeBase-config_.ports.peerBase),1000});
                int slot=1;
                for (;slot<slots;++slot) {
                    bool used=false;
                    for (const auto& entry:clients_) if (entry.second.channelPort==config_.ports.clientBase+slot) used=true;
                    if (!used) break;
                }
                while (reservedIds_.count(nextId_) && nextId_<0x40000000U) ++nextId_;
                if (slot>=slots || config_.ports.timeBase+slot>65535 || nextId_>=0x40000000U) {
                    detail::sendText(rep,"ERROR port-capacity-exhausted");
                    continue;
                }
                record.id = nextId_++;
                record.host = request->field(0, "localhost");
                record.channelPort = config_.ports.clientBase + slot;
                record.peerPort = config_.ports.peerBase + slot;
                record.timePort = config_.ports.timeBase + slot;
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
            if (ready.wait_for(std::chrono::seconds(2))!=std::future_status::ready) {
                removeClient(record.id,"channel did not bind");
                detail::sendText(rep,"ERROR channel-timeout");
                continue;
            }
            try { ready.get(); } catch (...) {
                removeClient(record.id,"channel bind failed");
                detail::sendText(rep,"ERROR channel-bind-failed");
                continue;
            }

            Message welcome;
            welcome.type = msg::Welcome;
            welcome.fields = {std::to_string(record.id), std::to_string(record.channelPort),
                              std::to_string(record.peerPort), std::to_string(record.timePort),
                              modeName(config_.mode),formatName(config_.format),config_.levelVersion};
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
            bound->set_exception(std::current_exception());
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

            const auto request = decodeWire(*text);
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
                // (the stale-client check above already proved field 0 == id,
                //  so a client can only ever speak as itself)
                if (request->type == msg::State && !request->entities.empty()) {
                    EntityState state = request->entities.front();
                    state.id = id;
                    state.kind = EntityKind::Player;
                    it->second.state = std::move(state);
                }
            }
            if (request->type == msg::Event && eventHandler_) eventHandler_(id, *request);
            if (config_.replyDelayMs>0) std::this_thread::sleep_for(std::chrono::milliseconds(config_.replyDelayMs));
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

    std::set<object::ObjectId> playerIds;
    for (const auto& p:players) { applyReplica(scene_,p); playerIds.insert(p.id); }
    for (auto id:scene_.view<Replica>()) {
        if (scene_.get<Replica>(id).kind==EntityKind::Player && !playerIds.count(id)) scene_.remove(id);
    }
    scene_.flushRemovals();

    if (config_.mode != ServerMode::LobbyOnly) {
        // Server-owned objects follow the SERVER's timeline, so they are in the
        // same place for every client no matter how fast any client runs.
        for (const auto& path:config_.platforms) {
            auto& t=scene_.get<object::Transform>(path.id);
            const auto& motion=scene_.get<object::MovementPath>(path.id);
            t=motion.at(serverTimeUs,t.width,t.height);
            const auto period=std::max<int64_t>(2,motion.periodUs);
            const auto phase=((serverTimeUs%period)+period)%period;
            const float sign=phase<period/2?1.0f:-1.0f;
            scene_.set(path.id,object::Body{sign*(motion.endX-motion.startX)*2'000'000/period,
                                          sign*(motion.endY-motion.startY)*2'000'000/period,false});
            world.entities.push_back(captureReplica(scene_,path.id));
        }
        if (simulate_) {
            std::vector<EntityState> extra = simulate_(dt, serverTimeUs, players);
            for (const auto& e:extra) { applyReplica(scene_,e); world.entities.push_back(captureReplica(scene_,e.id)); }
        }
    }

    if (config_.mode == ServerMode::ClientServer) {
        for (auto id:playerIds) world.entities.push_back(captureReplica(scene_,id));
    } else {
        world.peers = directory();
    }

    detail::sendText(*zmq_->publisher, encodeWire(world,config_.format), zmq::send_flags::dontwait);

    // Milestone 4: events ride on the same PUB socket, on the EVENT topic.
    // First send is immediate; repeats every 100 ms for 1 s cover a dropped
    // message. Receivers deduplicate.
    {
        std::lock_guard<std::mutex> lock(eventMutex_);
        const int64_t now = realMs();
        for (auto& out : eventOutbox_) {
            if (out.sends == 0) out.firstMs = now;
            if (out.sends == 0 || now - out.lastMs >= 100) {
                detail::sendText(*zmq_->publisher, out.wire, zmq::send_flags::dontwait);
                out.lastMs = now;
                ++out.sends;
            }
        }
        eventOutbox_.erase(std::remove_if(eventOutbox_.begin(), eventOutbox_.end(),
            [&](const OutgoingEvent& out) { return now - out.firstMs > 1000; }), eventOutbox_.end());
    }
}

} // namespace engine::net
