// Client side of the client-server architecture (Project 2, Sections 2 and 4).
//
// One background network thread:
//   1. joins through the server's join socket (retrying until it answers),
//   2. sends this client's character on its dedicated REQ/REP channel once per
//      interval of GAME time (so the message rate follows the time scale),
//      and a heartbeat in REAL time so a paused client is not dropped,
//   3. keeps only the newest world snapshot from the server's PUB socket.
// The game loop only calls the mutex-protected setters/getters, so it never
// waits on the network.
#include "engine/net/NetworkSession.hpp"
#include "ZmqHelpers.hpp"
#include "engine/time/Sleep.hpp"

#include <atomic>
#include <deque>
#include <iostream>
#include <mutex>
#include <optional>
#include <thread>

namespace engine::net {

namespace {

using namespace std::chrono_literals;

constexpr int64_t kRejoinAfterMs = 5'000;
constexpr std::size_t kMaxQueuedEvents = 256;

class ClientSession final : public NetworkSession {
public:
    explicit ClientSession(SessionConfig config) : config_(std::move(config)) {}
    ~ClientSession() override { stop(); }

    void start(time::Timeline& gameTime) override {
        if (thread_.joinable()) return;
        gameTime_ = &gameTime;
        running_ = true;
        thread_ = std::thread(&ClientSession::networkLoop, this);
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

    // Milestone 4. Events go out on the same REQ/REP channel as STATE, which
    // is reliable and ordered, and are retried until the server answers OK.
    void sendEvent(const Message& event) override {
        std::lock_guard<std::mutex> lock(m_);
        if (eventOut_.size() >= kMaxQueuedEvents) {
            eventOut_.pop_front();
            if (eventsDropped_++ == 0) std::cerr << "[client] event queue full: dropping the oldest event\n";
        }
        eventOut_.push_back(event);
    }
    std::size_t droppedEvents() const override { return eventsDropped_.load(); }
    std::vector<Message> drainEvents() override {
        std::lock_guard<std::mutex> lock(m_);
        std::vector<Message> result(std::make_move_iterator(eventIn_.begin()),
                                    std::make_move_iterator(eventIn_.end()));
        eventIn_.clear();
        return result;
    }

    std::vector<EntityState> remoteEntities() override {
        const uint32_t self = id_.load();
        std::lock_guard<std::mutex> lock(m_);
        std::vector<EntityState> result;
        result.reserve(world_.size());
        for (const EntityState& e : world_) {
            if (e.kind == EntityKind::Player && e.id == self) continue;  // drawn locally
            result.push_back(e);
        }
        return result;
    }

    std::string statusText() override {
        const uint32_t id = id_.load();
        if (id == 0) return "client | connecting to " + config_.serverHost + "...";
        std::lock_guard<std::mutex> lock(m_);
        return "client #" + std::to_string(id) + " | sent " + std::to_string(sendRate_) +
               " states/s | " + std::to_string(world_.size()) + " entities";
    }

private:
    // ---- network thread only ----------------------------------------------

    int64_t realMs() { return realTime_.getTime() / 1'000'000; }

    bool join(zmq::context_t& context) {
        zmq::socket_t req = detail::makeSocket(context, zmq::socket_type::req);
        req.connect(endpoint(config_.serverHost, config_.ports.join));
        Message request{msg::Join, {config_.advertiseHost,formatName(config_.format),config_.levelVersion}, {}, {}};
        if (!detail::sendText(req, encode(request))) return false;
        const auto reply = detail::recvText(req, config_.requestTimeoutMs);
        if (!reply) return false;
        const auto welcome = decode(*reply);
        if (!welcome || welcome->type != msg::Welcome) return false;
        if (welcome->field(5,"text")!=formatName(config_.format) || welcome->field(6)!=config_.levelVersion) return false;
        if (welcome->field(4) != modeName(ServerMode::ClientServer)) {
            std::cerr << "[client] Server is not in client-server mode (mode="
                      << welcome->field(4) << "). Start the client with the matching flag.\n";
            return false;
        }
        channelPort_ = static_cast<int>(welcome->fieldInt(1));
        id_ = static_cast<uint32_t>(welcome->fieldInt(0));
        std::cout << "[client] Joined as #" << id_.load() << " (channel port " << channelPort_ << ")\n";
        return id_.load() != 0;
    }

    // Lazy pirate pattern: a REQ socket is stuck forever if a reply never
    // comes, so on timeout it is closed and recreated.
    void resetChannel(zmq::context_t& context) {
        channel_.reset();
        channel_.emplace(detail::makeSocket(context, zmq::socket_type::req));
        channel_->connect(endpoint(config_.serverHost, channelPort_));
    }

    enum class Reply { Ok, Unknown, NoAnswer };

    // Sends one request on the channel and waits for the reply.
    void receiveWorld(zmq::socket_t& sub) {
        if (auto text=detail::tryRecvText(sub)) {
            if (auto world=decodeWire(*text);world && world->type==msg::World) {
                std::lock_guard<std::mutex> lock(m_);
                world_=std::move(world->entities);
            }
        }
    }

    // Milestone 4: events use their own SUB socket. The WORLD socket above is
    // conflated (keeps only the newest message), which would silently discard
    // events, so they must not share it.
    void receiveEvents(zmq::socket_t& eventSub) {
        while (auto text = detail::tryRecvText(eventSub)) {
            if (auto event = decodeWire(*text); event && event->type == msg::Event) {
                std::lock_guard<std::mutex> lock(m_);
                if (eventIn_.size() < 1024) eventIn_.push_back(std::move(*event));
            }
        }
    }

    Reply request(zmq::context_t& context, const std::string& text, zmq::socket_t& sub) {
        if (!channel_) resetChannel(context);
        if (!detail::sendText(*channel_, text)) return Reply::NoAnswer;
        std::optional<std::string> reply;
        const auto deadline=realMs()+config_.requestTimeoutMs;
        while (running_ && realMs()<deadline) {
            receiveWorld(sub);
            reply=detail::tryRecvText(*channel_);
            if (reply) break;
            time::preciseSleep(1'000'000);
        }
        if (!reply) {
            resetChannel(context);
            return Reply::NoAnswer;
        }
        const auto parsed = decode(*reply);
        if (parsed && parsed->type == msg::Ok) return Reply::Ok;
        return Reply::Unknown;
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

    void networkLoop() {
        zmq::context_t context(1);
        try {
            run(context);
        } catch (const std::exception& error) {
            std::cerr << "[client] Network thread stopped: " << error.what() << '\n';
        }
        channel_.reset();  // every socket must close before the context does
    }

    void run(zmq::context_t& context) {
        zmq::socket_t sub = detail::makeSocket(context, zmq::socket_type::sub);
        // Keep only the newest snapshot: if the server publishes faster than
        // this client reads, old snapshots are dropped instead of queuing up.
        // Must be set before connect().
        sub.set(zmq::sockopt::conflate, 1);
        sub.set(zmq::sockopt::subscribe, msg::World);
        sub.connect(endpoint(config_.serverHost, config_.ports.publish));
        zmq::socket_t eventSub = detail::makeSocket(context, zmq::socket_type::sub);
        eventSub.set(zmq::sockopt::subscribe, msg::Event);
        eventSub.connect(endpoint(config_.serverHost, config_.ports.publish));

        uint64_t seq = 0;
        bool resendState = false;  // last state was not delivered: send it again
        bool lastRequestWasState = false;
        int64_t lastReplyMs = 0;   // last time the server answered us
        int64_t lastSendGameUs = 0;
        int64_t lastMessageMs = 0;

        while (running_) {
            // 1. Join (or rejoin after the server forgot us).
            if (id_.load() == 0) {
                if (join(context)) {
                    resetChannel(context);
                    lastReplyMs = realMs();
                    lastSendGameUs = gameTime_->getTime() - config_.sendIntervalGameUs;
                    lastMessageMs = realMs();
                } else {
                    std::this_thread::sleep_for(250ms);
                    continue;
                }
            }

            // 2. Newest world snapshot, plus any events from the server.
            receiveWorld(sub);
            receiveEvents(eventSub);

            // 3. Send state on the game-time interval, else heartbeat on real time.
            const int64_t gameNow = gameTime_->getTime();
            const int64_t nowMs = realMs();
            std::optional<std::string> outgoing;
            const uint32_t id = id_.load();

            const bool due = gameNow - lastSendGameUs >= config_.sendIntervalGameUs;
            const bool urgent = sendNow_.exchange(false);
            // Heartbeats (real time) also carry our state: while our game time
            // is frozen (paused) nothing is sent on the schedule, and the server
            // must still learn that we paused.
            const bool heartbeatDue = nowMs - lastMessageMs >= config_.heartbeatIntervalMs;
            const auto scheduleBefore = lastSendGameUs;
            if (due || resendState || urgent || heartbeatDue) {
                std::optional<EntityState> state;
                {
                    std::lock_guard<std::mutex> lock(m_);
                    state = localState_;
                }
                if (state) {
                    state->id = id;
                    state->kind = EntityKind::Player;
                    Message message{msg::State,
                                    {std::to_string(id), std::to_string(++seq), std::to_string(gameNow)},
                                    {*state},
                                    {}};
                    outgoing = encodeWire(message,config_.format);
                }
                // Advance by exactly one interval (not to "now"), so a loop that
                // wakes late still keeps the correct average rate. If far behind
                // (e.g. after a long stall), restart the schedule instead of bursting.
                if (due) {
                    lastSendGameUs += config_.sendIntervalGameUs;
                    if (gameNow - lastSendGameUs > 4 * config_.sendIntervalGameUs) lastSendGameUs = gameNow;
                }
            }
            if (!outgoing && heartbeatDue) {  // no state yet: plain heartbeat
                outgoing = std::string(msg::Heartbeat) + " " + std::to_string(id);
            }

            // Alternate with state traffic so a slow connection cannot starve events.
            bool sendingEvent = false;
            if (!outgoing || lastRequestWasState) {
                std::lock_guard<std::mutex> lock(m_);
                // An event stamped with an id from before a rejoin would be
                // answered UNKNOWN and force another rejoin, so drop it.
                while (!eventOut_.empty() && eventOut_.front().fieldInt(0) != static_cast<int64_t>(id)) {
                    eventOut_.pop_front();
                }
                if (!eventOut_.empty()) {
                    // A deferred state did not consume its send interval or
                    // urgent flag. It remains eligible on the next iteration.
                    if (outgoing && outgoing->rfind(msg::State, 0) == 0) {
                        lastSendGameUs = scheduleBefore;
                        if (urgent) sendNow_ = true;
                    }
                    outgoing = encodeWire(eventOut_.front(), config_.format);
                    sendingEvent = true;
                }
            }

            if (outgoing) {
                const bool isState = outgoing->rfind(msg::State, 0) == 0;
                const bool scheduled = isState && due;  // only these count toward the Section 4 rate
                const Reply reply = request(context, *outgoing,sub);
                lastRequestWasState = isState;
                // A paused client sends its state only once, so a lost state
                // message must be retried or the client would stay invisible.
                if (isState) resendState = reply != Reply::Ok;

                if (reply == Reply::Ok) {
                    if (sendingEvent) {
                        std::lock_guard<std::mutex> lock(m_);
                        if (!eventOut_.empty()) eventOut_.pop_front();
                    }
                    lastReplyMs = realMs();
                    lastMessageMs = nowMs;
                    if (scheduled) recordSend();
                } else if (reply == Reply::Unknown || realMs() - lastReplyMs > kRejoinAfterMs) {
                    // The server forgot us (e.g. it restarted), or has been
                    // silent for a long time: start over with a fresh join.
                    // Short outages are ridden out by the lazy-pirate retries.
                    std::cerr << "[client] Lost contact with server; rejoining.\n";
                    id_ = 0;
                    channel_.reset();
                }
            }

            updateSendRate();
            time::preciseSleep(1'000'000);
        }

        // Tell the server we are leaving, so our character disappears at once.
        if (id_.load() != 0 && channel_) {
            detail::sendText(*channel_, std::string(msg::Bye) + " " + std::to_string(id_.load()));
            detail::recvText(*channel_, 200);
        }
    }

    SessionConfig config_;
    time::Timeline* gameTime_ = nullptr;
    time::Timeline realTime_{time::systemClock()};

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> id_{0};
    std::atomic<bool> sendNow_{false};

    // Network-thread-only state.
    int channelPort_ = 0;
    std::optional<zmq::socket_t> channel_;
    std::deque<int64_t> sendTimes_;

    // Shared with the game thread (guarded by m_).
    std::mutex m_;
    std::optional<EntityState> localState_;
    std::vector<EntityState> world_;
    std::deque<Message> eventOut_;   // Milestone 4
    std::atomic<std::size_t> eventsDropped_{0};
    std::deque<Message> eventIn_;    // Milestone 4
    int sendRate_ = 0;
};

} // namespace

std::unique_ptr<NetworkSession> makeClientSession(const SessionConfig& config) {
    return std::make_unique<ClientSession>(config);
}

} // namespace engine::net
