// Peer side of the peer-to-peer architecture (Project 2, Section 5).
//
// Player data never passes through the server:
//   - each peer binds its own PUB socket and publishes its character there,
//   - each peer connects one SUB socket to every other peer's PUB socket.
// The server only hands out ids and publishes the peer directory, so peers can
// join at any time and connect to newcomers as they appear.
//
// Option 1 (hybrid): the server also owns the moving platforms and publishes
//   them, exactly as in client-server mode.
// Option 2 (decentralized, ENGINE_DECENTRALIZED_P2P): the server only shares
//   addresses. Each peer computes platforms itself from a shared world clock
//   that peers agree on by exchanging timestamps. Nobody owns the platforms.
#include "engine/net/NetworkSession.hpp"
#include "ZmqHelpers.hpp"
#include "engine/time/Sleep.hpp"

#ifdef ENGINE_DECENTRALIZED_P2P
#include "engine/net/WorldClock.hpp"
#endif

#include <atomic>
#include <deque>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

namespace engine::net {

namespace {

using namespace std::chrono_literals;

struct RemotePlayer {
    EntityState state;
    uint64_t seq = 0;
    int64_t lastHeardMs = 0;
};

class PeerSession final : public NetworkSession {
public:
    explicit PeerSession(SessionConfig config)
        : config_(std::move(config))
#ifdef ENGINE_DECENTRALIZED_P2P
          , worldClock_(config_.clockSkewUs)
#endif
    {
    }

    ~PeerSession() override { stop(); }

    void start(time::Timeline& gameTime) override {
        if (thread_.joinable()) return;
        gameTime_ = &gameTime;
        running_ = true;
        thread_ = std::thread(&PeerSession::networkLoop, this);
    }

    void stop() override {
        running_ = false;
        if (thread_.joinable()) thread_.join();
    }

    bool isConnected() const override { return id_.load() != 0; }
    uint32_t localId() const override { return id_.load(); }

    void setLocalState(const EntityState& state) override {
        std::lock_guard<std::mutex> lock(m_);
        localState_ = state;
    }

    void sendNow() override { sendNow_ = true; }

    std::vector<EntityState> remoteEntities() override {
        std::vector<EntityState> result;
#ifdef ENGINE_DECENTRALIZED_P2P
        if (config_.decentralized && worldClock_.isInitialized()) {
            result = platformStatesAt(config_.platforms, worldClock_.nowUs());
        }
#endif
        std::lock_guard<std::mutex> lock(m_);
        if (!config_.decentralized) result = serverPlatforms_;
        for (const auto& [id, player] : players_) result.push_back(player.state);
        return result;
    }

    std::string statusText() override {
        const uint32_t id = id_.load();
        if (id == 0) return "peer | connecting to " + config_.serverHost + "...";
        std::lock_guard<std::mutex> lock(m_);
        std::string text = "peer #" + std::to_string(id) + (config_.decentralized ? " (no authority)" : " (hybrid)") +
                           " | " + std::to_string(players_.size()) + " peers | sent " +
                           std::to_string(sendRate_) + " states/s";
        if (!serverReachable_) text += " | server unreachable";
        if (!syncText_.empty()) text += " | " + syncText_;
        return text;
    }

private:
    int64_t realMs() { return realTime_.getTime() / 1'000'000; }

    // ---- joining ------------------------------------------------------------

    bool join(zmq::context_t& context, std::vector<PeerInfo>& initialPeers) {
        zmq::socket_t req = detail::makeSocket(context, zmq::socket_type::req);
        req.connect(endpoint(config_.serverHost, config_.ports.join));
        Message request{msg::Join, {config_.advertiseHost,formatName(config_.format),config_.levelVersion}, {}, {}};
        if (!detail::sendText(req, encode(request))) return false;
        const auto reply = detail::recvText(req, config_.requestTimeoutMs);
        if (!reply) return false;
        const auto welcome = decodeWire(*reply);
        if (!welcome || welcome->type != msg::Welcome) return false;
        if (welcome->field(5,"text")!=formatName(config_.format) || welcome->field(6)!=config_.levelVersion) return false;

        const std::string expected =
            modeName(config_.decentralized ? ServerMode::LobbyOnly : ServerMode::PeerToPeer);
        if (welcome->field(4) != expected) {
            std::cerr << "[peer] Server mode is '" << welcome->field(4) << "' but this peer needs '"
                      << expected << "'. Start the server with the matching flag.\n";
            return false;
        }

        channelPort_ = static_cast<int>(welcome->fieldInt(1));
        peerPort_ = static_cast<int>(welcome->fieldInt(2));
        timePort_ = static_cast<int>(welcome->fieldInt(3));
        initialPeers = welcome->peers;
        id_ = static_cast<uint32_t>(welcome->fieldInt(0));
        std::cout << "[peer] Joined as #" << id_.load() << ", publishing on port " << peerPort_ << '\n';
        return id_.load() != 0;
    }

    // ---- peer connections -----------------------------------------------------

    // Connects to peers that appeared in the directory and drops peers that
    // left it. The directory arrives with every server snapshot, so a missed
    // message never leaves a peer permanently unconnected.
    void reconcile(zmq::socket_t& peerSub, const std::vector<PeerInfo>& directory) {
        const uint32_t self = id_.load();
        std::set<uint32_t> present;
        for (const PeerInfo& peer : directory) {
            if (peer.id == self) continue;
            present.insert(peer.id);
            if (connected_.count(peer.id)) continue;
            const std::string ep = endpoint(peer.host, peer.peerPort);
            peerSub.connect(ep);
            connected_[peer.id] = ep;
            directory_[peer.id] = peer;
            std::cout << "[peer] Connected to peer #" << peer.id << " at " << ep << '\n';
        }
        for (auto it = connected_.begin(); it != connected_.end();) {
            if (present.count(it->first)) {
                ++it;
                continue;
            }
            try {
                peerSub.disconnect(it->second);
            } catch (const zmq::error_t&) {
                // already disconnected
            }
            std::cout << "[peer] Peer #" << it->first << " left\n";
            {
                std::lock_guard<std::mutex> lock(m_);
                players_.erase(it->first);
            }
            directory_.erase(it->first);
            it = connected_.erase(it);
        }
    }

    void receivePlayers(zmq::socket_t& peerSub) {
        // No conflate here: several peers publish into this one socket, and
        // conflate would keep only the newest message from ANY peer, silently
        // dropping the others. Instead drain everything and keep the newest
        // state per peer, using the sequence number to ignore stale messages.
        while (auto text = detail::tryRecvText(peerSub)) {
            const auto message = decodeWire(*text);
            if (!message || message->type != msg::Player || message->entities.empty()) continue;
            const auto id = static_cast<uint32_t>(message->fieldInt(0));
            const auto seq = static_cast<uint64_t>(message->fieldInt(1));
            if (id == 0 || id == id_.load()) continue;

            std::lock_guard<std::mutex> lock(m_);
            RemotePlayer& player = players_[id];
            if (seq <= player.seq && player.seq != 0) continue;
            player.seq = seq;
            player.state = message->entities.front();
            player.state.id = id;
            player.state.kind = EntityKind::Player;
            player.lastHeardMs = realMs();
        }
    }

    void expirePlayers() {
        const int64_t now = realMs();
        std::lock_guard<std::mutex> lock(m_);
        for (auto it = players_.begin(); it != players_.end();) {
            if (now - it->second.lastHeardMs > config_.remoteTimeoutMs) it = players_.erase(it);
            else ++it;
        }
    }

    // ---- server channel -------------------------------------------------------

    void resetChannel(zmq::context_t& context) {
        channel_.reset();
        channel_.emplace(detail::makeSocket(context, zmq::socket_type::req));
        channel_->connect(endpoint(config_.serverHost, channelPort_));
    }

    // Keeps us in the server's directory.
    //   Option 1 (hybrid): sends STATE (our character), so server-owned objects
    //     can react to players. The server uses it for its simulation but
    //     never relays it: other peers receive our character directly from us.
    //   Option 2 (decentralized): sends only a bare HEARTBEAT. The lobby is an
    //     address book and receives no game data at all.
    bool updateServer(zmq::context_t& context, uint64_t seq) {
        if (!channel_) resetChannel(context);
        std::optional<EntityState> state;
        if (!config_.decentralized) {
            std::lock_guard<std::mutex> lock(m_);
            state = localState_;
        }
        const uint32_t id = id_.load();
        std::string text;
        if (state) {
            state->id = id;
            state->kind = EntityKind::Player;
            Message message{msg::State,
                            {std::to_string(id), std::to_string(seq), std::to_string(gameTime_->getTime())},
                            {*state},
                            {}};
            text = encodeWire(message,config_.format);
        } else {
            text = std::string(msg::Heartbeat) + " " + std::to_string(id);
        }
        detail::sendText(*channel_, text);
        const auto reply = detail::recvText(*channel_, config_.requestTimeoutMs);
        if (!reply) {
            resetChannel(context);  // lazy pirate: a stuck REQ socket is replaced
            return false;
        }
        return reply->rfind(msg::Ok, 0) == 0;
    }

    void recordSend() { sendTimes_.push_back(realMs()); }

    // Sends in the last real second. Refreshed every loop, so the rate drops
    // to 0 when sending stops (e.g. while paused).
    void updateSendRate() {
        const int64_t now = realMs();
        while (!sendTimes_.empty() && now - sendTimes_.front() > 1000) sendTimes_.pop_front();
        std::lock_guard<std::mutex> lock(m_);
        sendRate_ = static_cast<int>(sendTimes_.size());
    }

#ifdef ENGINE_DECENTRALIZED_P2P
    // ---- option 2: world clock agreement --------------------------------------

    // The reference is the lowest-id peer still present. It never decides
    // platform positions; it only anchors when "time zero" was.
    std::optional<PeerInfo> referencePeer() const {
        const uint32_t self = id_.load();
        std::optional<PeerInfo> best;
        for (const auto& [id, peer] : directory_) {
            if (id < self && (!best || id < best->id)) best = peer;
        }
        return best;
    }

    bool syncWith(zmq::context_t& context, const PeerInfo& reference) {
        constexpr int kSamples = 8;
        constexpr int kTimeoutMs = 200;
        auto req = std::make_optional(detail::makeSocket(context, zmq::socket_type::req));
        req->connect(endpoint(reference.host, reference.timePort));

        int64_t bestRtt = INT64_MAX;
        int64_t bestOffset = 0;
        for (int i = 0; i < kSamples && running_; ++i) {
            const int64_t t0 = worldClock_.localUs();
            detail::sendText(*req, msg::Time);
            const auto reply = detail::recvText(*req, kTimeoutMs);
            const int64_t t1 = worldClock_.localUs();
            if (!reply) {
                req.reset();
                req.emplace(detail::makeSocket(context, zmq::socket_type::req));
                req->connect(endpoint(reference.host, reference.timePort));
                continue;
            }
            const auto message = decodeWire(*reply);
            if (!message || message->type != msg::Time || message->fields.empty()) continue;
            const int64_t referenceWorldUs = message->fieldInt(0, INT64_MIN);
            if (referenceWorldUs == INT64_MIN) continue;

            // Cristian's algorithm: the reference read its clock roughly
            // halfway through the round trip.
            const int64_t rtt = t1 - t0;
            if (rtt < bestRtt) {
                bestRtt = rtt;
                bestOffset = referenceWorldUs + rtt / 2 - t1;
            }
        }
        if (bestRtt == INT64_MAX) return false;

        worldClock_.correctTo(bestOffset);
        std::lock_guard<std::mutex> lock(m_);
        syncText_ = "synced to #" + std::to_string(reference.id) + ", rtt " + std::to_string(bestRtt) + "us";
        return true;
    }

    void serveTimeRequests(zmq::socket_t& timeRep) {
        while (auto text = detail::tryRecvText(timeRep)) {
            const std::string reply = worldClock_.isInitialized()
                                          ? std::string(msg::Time) + " " + std::to_string(worldClock_.nowUs())
                                          : std::string(msg::Time) + " -";
            detail::sendText(timeRep, reply);
        }
    }
#endif

    // ---- main loop ------------------------------------------------------------

    void networkLoop() {
        zmq::context_t context(1);
        try {
            run(context);
        } catch (const std::exception& error) {
            std::cerr << "[peer] Network thread stopped: " << error.what() << '\n';
        }
        channel_.reset();
    }

    void run(zmq::context_t& context) {
#ifndef ENGINE_DECENTRALIZED_P2P
        if (config_.decentralized) {
            std::cerr << "[peer] This build has no decentralized mode (ENGINE_DECENTRALIZED_P2P is OFF).\n";
            return;
        }
#endif
        std::vector<PeerInfo> initialPeers;
        while (running_ && !join(context, initialPeers)) std::this_thread::sleep_for(250ms);
        if (!running_) return;

        zmq::socket_t pub = detail::makeSocket(context, zmq::socket_type::pub);
        pub.bind(endpoint(config_.bindAddress, peerPort_));

        zmq::socket_t peerSub = detail::makeSocket(context, zmq::socket_type::sub);
        peerSub.set(zmq::sockopt::subscribe, msg::Player);

        zmq::socket_t serverSub = detail::makeSocket(context, zmq::socket_type::sub);
        serverSub.set(zmq::sockopt::conflate, 1);  // one publisher: newest snapshot is enough
        serverSub.set(zmq::sockopt::subscribe, msg::World);
        serverSub.connect(endpoint(config_.serverHost, config_.ports.publish));

        reconcile(peerSub, initialPeers);
        resetChannel(context);

#ifdef ENGINE_DECENTRALIZED_P2P
        std::optional<zmq::socket_t> timeRep;
        int64_t lastSyncMs = 0;
        if (config_.decentralized) {
            timeRep.emplace(detail::makeSocket(context, zmq::socket_type::rep));
            timeRep->bind(endpoint(config_.bindAddress, timePort_));
            const auto reference = referencePeer();
            if (!reference || !config_.clockSync || !syncWith(context, *reference)) {
                worldClock_.startNewWorld();
                std::lock_guard<std::mutex> lock(m_);
                syncText_ = reference && config_.clockSync ? "sync failed, own clock"
                            : reference                    ? "sync disabled, own clock"
                                                           : "started the world";
            }
            lastSyncMs = realMs();
        }
#endif

        uint64_t seq = 0;
        int64_t lastSendGameUs = gameTime_->getTime() - config_.sendIntervalGameUs;
        int64_t lastServerUpdateMs = 0;
        uint64_t serverSeq = 0;
        int64_t lastPublishMs = 0;

        while (running_) {
            receivePlayers(peerSub);

            if (auto text = detail::tryRecvText(serverSub)) {
                if (auto world = decodeWire(*text); world && world->type == msg::World) {
                    reconcile(peerSub, world->peers);
                    if (!config_.decentralized) {
                        std::lock_guard<std::mutex> lock(m_);
                        serverPlatforms_ = std::move(world->entities);
                    }
                }
            }

#ifdef ENGINE_DECENTRALIZED_P2P
            if (timeRep) {
                serveTimeRequests(*timeRep);
                // Periodic resync corrects slow drift between machines' clocks.
                if (config_.clockSync && realMs() - lastSyncMs > 5'000) {
                    if (const auto reference = referencePeer()) syncWith(context, *reference);
                    lastSyncMs = realMs();
                }
            }
#endif

            // Publish our character directly to the other peers, once per
            // interval of GAME time (Section 4 behavior carries over).
            // PUB/SUB drops messages sent before a subscriber connects, and a
            // paused peer's game time is frozen. So besides the game-time
            // schedule, the current state is re-published at the heartbeat
            // rate in REAL time; peers that connect later (or missed the only
            // message of a paused peer) still learn where this peer is.
            // These refreshes are not counted in the Section 4 send rate.
            const int64_t gameNow = gameTime_->getTime();
            const bool due = gameNow - lastSendGameUs >= config_.sendIntervalGameUs;
            const bool refresh = realMs() - lastPublishMs >= config_.heartbeatIntervalMs;
            const bool urgent = sendNow_.exchange(false);
            if (due || refresh || urgent) {
                std::optional<EntityState> state;
                {
                    std::lock_guard<std::mutex> lock(m_);
                    state = localState_;
                }
                if (state) {
                    state->id = id_.load();
                    state->kind = EntityKind::Player;
                    Message message{msg::Player, {std::to_string(id_.load()), std::to_string(++seq)}, {*state}, {}};
                    detail::sendText(pub, encodeWire(message,config_.format), zmq::send_flags::dontwait);
                    lastPublishMs = realMs();
                    if (due) recordSend();
                }
                if (due) {
                    // Drift-free schedule (see ClientSession).
                    lastSendGameUs += config_.sendIntervalGameUs;
                    if (gameNow - lastSendGameUs > 4 * config_.sendIntervalGameUs) lastSendGameUs = gameNow;
                }
            }

            // Update the server: keeps us in the directory, and gives its
            // simulation our position (hybrid mode). Only our own server
            // thread waits on this; other peers are never held up by it.
            const int64_t serverInterval =
                config_.decentralized ? config_.heartbeatIntervalMs : config_.serverUpdateIntervalMs;
            if (urgent || realMs() - lastServerUpdateMs >= serverInterval) {
                const bool ok = updateServer(context, ++serverSeq);
                lastServerUpdateMs = realMs();
                std::lock_guard<std::mutex> lock(m_);
                serverReachable_ = ok;
            }

            expirePlayers();
            updateSendRate();
            time::preciseSleep(1'000'000);
        }

        if (channel_) {
            detail::sendText(*channel_, std::string(msg::Bye) + " " + std::to_string(id_.load()));
            detail::recvText(*channel_, 200);
        }
    }

    SessionConfig config_;
    time::Timeline* gameTime_ = nullptr;
    time::Timeline realTime_{time::systemClock()};
#ifdef ENGINE_DECENTRALIZED_P2P
    WorldClock worldClock_;
#endif

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> id_{0};
    std::atomic<bool> sendNow_{false};

    // Network-thread-only state.
    int channelPort_ = 0, peerPort_ = 0, timePort_ = 0;
    std::optional<zmq::socket_t> channel_;
    std::map<uint32_t, std::string> connected_;
    std::map<uint32_t, PeerInfo> directory_;
    std::deque<int64_t> sendTimes_;

    // Shared with the game thread (guarded by m_).
    mutable std::mutex m_;
    std::optional<EntityState> localState_;
    std::map<uint32_t, RemotePlayer> players_;
    std::vector<EntityState> serverPlatforms_;  // everything the server publishes (e.g. platforms)
    int sendRate_ = 0;
    bool serverReachable_ = true;
    std::string syncText_;
};

} // namespace

std::unique_ptr<NetworkSession> makePeerSession(const SessionConfig& config) {
    return std::make_unique<PeerSession>(config);
}

} // namespace engine::net
