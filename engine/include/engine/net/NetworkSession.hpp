#pragma once
#include "engine/net/Message.hpp"
#include "engine/net/Protocol.hpp"
#include "engine/net/WireCodec.hpp"
#include "engine/time/Timeline.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace engine::net {

struct SessionConfig {
    std::string serverHost = "localhost";
    std::string advertiseHost = "localhost";  // how other peers reach this one
    std::string bindAddress = "*";            // where a peer listens ("127.0.0.1" = this machine only)
    Ports ports;
    WireFormat format = WireFormat::Text;
    std::string levelVersion;

    // Section 4: state is sent once per interval of this client's GAME time,
    // so a client at 2x sends twice as often, at 0.5x half as often, and not
    // at all while paused.
    int64_t sendIntervalGameUs = 16'000;
    // Heartbeats keep a paused client connected (measured in REAL time).
    // They carry the latest local state, so the server still learns about
    // changes made while this client's game time is frozen.
    int64_t heartbeatIntervalMs = 500;
    // Peer-to-peer (hybrid): how often a peer also sends its own state to the
    // server, so server-owned objects can react to players (REAL time).
    // The server uses these states for its simulation but does not relay them.
    int64_t serverUpdateIntervalMs = 50;
    int requestTimeoutMs = 500;
    int64_t remoteTimeoutMs = 3'000;

    // Section 5 option 2 (decentralized peers only).
    bool decentralized = false;
    std::vector<PlatformPath> platforms;  // computed locally from world time
    bool clockSync = true;                // false: skip sync (to show drift)
    int64_t clockSkewUs = 0;              // debug: pretend this clock is off
};

// The game's only view of the network. Client-server and peer-to-peer both
// implement it, so game code is identical in every architecture.
// All functions are thread-safe; networking runs on a background thread, so
// none of them block the game loop.
class NetworkSession {
public:
    virtual ~NetworkSession() = default;

    // gameTime drives the send rate (Section 4). It must outlive the session.
    virtual void start(time::Timeline& gameTime) = 0;
    virtual void stop() = 0;

    virtual bool isConnected() const = 0;
    virtual uint32_t localId() const = 0;

    // The game writes its own character; the network thread sends it.
    virtual void setLocalState(const EntityState& state) = 0;
    // Sends the current local state as soon as possible, outside the regular
    // game-time schedule. For important changes (e.g. paused, caught, restarted)
    // that must not wait: a paused game sends nothing on its game-time schedule.
    // Not counted in the Section 4 send rate.
    virtual void sendNow() = 0;
    // Everything else: other players and shared objects such as platforms.
    virtual std::vector<EntityState> remoteEntities() = 0;

    // Milestone 4: reliable-ish event delivery (NetworkEventBridge).
    // sendEvent queues an EVENT message for the server; drainEvents returns
    // the EVENT messages received since the last call. Both are thread-safe.
    // Sessions that cannot carry events (peer-to-peer) ignore them.
    virtual void sendEvent(const Message&) {}
    virtual std::vector<Message> drainEvents() { return {}; }
    // Events thrown away because the outgoing queue was full (never silent).
    virtual std::size_t droppedEvents() const { return 0; }

    // One line for a HUD or console, e.g. "client #2 | 62 msg/s".
    virtual std::string statusText() = 0;
};

std::unique_ptr<NetworkSession> makeClientSession(const SessionConfig& config);
std::unique_ptr<NetworkSession> makePeerSession(const SessionConfig& config);

} // namespace engine::net
