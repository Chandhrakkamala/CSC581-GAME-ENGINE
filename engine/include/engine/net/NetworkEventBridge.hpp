#pragma once
// NEW (Milestone 4). Connects EventManager + EventTypeRegistry to the existing
// ZeroMQ transport. The bridge never touches a socket: it hands finished
// EVENT messages to a Sender callback and receives them through receive(), so
// the same class serves the server (GameServer::publishEvent /
// setEventHandler) and clients (NetworkSession::sendEvent / drainEvents), and
// can be tested with no sockets at all.
//
// Rules, all enforced here:
//   * Only Local-origin events are sent. Events that arrived over the network
//     (Remote) or from a replay (Replay) are never sent, so nothing echoes.
//   * Client sends events whose route is ToServer. Server sends ToClients.
//   * The server accepts only ToServer events from clients, so a client can
//     never announce a Death or Spawn. A client accepts only ToClients events.
//   * (source, seq) identifies an event. Duplicates, which the server's
//     repeated publishing produces on purpose, are dropped.
//   * Network threads only push into a mutex-guarded inbox. pump() runs on the
//     simulation thread and is the only place the EventManager is touched.
#include "engine/event/EventManager.hpp"
#include "engine/event/EventRegistry.hpp"
#include "engine/net/Message.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace engine::net {

class NetworkEventBridge {
public:
    enum class Role { Client, Server };
    using Sender = std::function<void(const Message&)>;

    // localSource gives this machine's id when an event is sent: 0 for the
    // server, the assigned id for a client (read late, since a client learns
    // its id only after joining).
    NetworkEventBridge(event::EventManager& events, const event::EventTypeRegistry& registry,
                       Role role, Sender send, std::function<uint32_t()> localSource);
    ~NetworkEventBridge();
    NetworkEventBridge(const NetworkEventBridge&) = delete;
    NetworkEventBridge& operator=(const NetworkEventBridge&) = delete;

    // Thread-safe. `from` is the sending client's id on the server, ignored on
    // a client.
    void receive(uint32_t from, const Message& message);

    // Simulation thread: validate, deduplicate, deserialize and enqueue
    // received events with Origin::Remote. Call before dispatchDue().
    void pump();

    // Disabled while a replay plays, so regenerated events are not sent.
    void setEnabled(bool enabled) { enabled_ = enabled; }

    struct Stats {
        std::size_t sent = 0, received = 0, duplicates = 0;
        std::size_t rejected = 0;      // malformed, wrong route/sender, or failed authorize()
        std::size_t unauthorized = 0;  // the part of `rejected` that failed authorize()
        std::size_t overflowed = 0;    // dropped because the inbox was full (also in `rejected`)
    };
    Stats stats() const;

private:
    struct Inbound { uint32_t from; Message message; };

    void onDispatched(const std::any& payload, const event::EventInfo& info);
    void accept(const Inbound& inbound);
    bool seenBefore(uint32_t source, uint64_t seq);

    event::EventManager& events_;
    const event::EventTypeRegistry& registry_;
    Role role_;
    Sender send_;
    std::function<uint32_t()> localSource_;
    event::EventManager::SubscriptionId observer_ = 0;
    bool enabled_ = true;
    uint64_t nextSeq_ = 0;

    mutable std::mutex m_;
    std::deque<Inbound> inbox_;
    Stats stats_;
    std::set<std::pair<uint32_t, uint64_t>> seen_;
    std::deque<std::pair<uint32_t, uint64_t>> seenOrder_;
};

} // namespace engine::net
