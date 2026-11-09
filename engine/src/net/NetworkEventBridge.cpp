#include "engine/net/NetworkEventBridge.hpp"

#include "engine/net/Protocol.hpp"

#include <charconv>

namespace engine::net {
namespace {
constexpr std::size_t kMaxInbox = 4096;
constexpr std::size_t kMaxRemembered = 8192;

template<class T> bool parse(const std::string& text, T& out) {
    const auto* end = text.data() + text.size();
    const auto r = std::from_chars(text.data(), end, out);
    return !text.empty() && r.ec == std::errc() && r.ptr == end;
}
} // namespace

NetworkEventBridge::NetworkEventBridge(event::EventManager& events,
                                       const event::EventTypeRegistry& registry, Role role,
                                       Sender send, std::function<uint32_t()> localSource)
    : events_(events), registry_(registry), role_(role), send_(std::move(send)),
      localSource_(std::move(localSource)) {
    observer_ = events_.addObserver([this](const std::any& payload, const event::EventInfo& info) {
        onDispatched(payload, info);
    });
}

NetworkEventBridge::~NetworkEventBridge() { events_.removeObserver(observer_); }

NetworkEventBridge::Stats NetworkEventBridge::stats() const {
    std::lock_guard<std::mutex> lock(m_);
    return stats_;
}

// ---- outbound: runs on the simulation thread, after the handlers ran ----------

void NetworkEventBridge::onDispatched(const std::any& payload, const event::EventInfo& info) {
    if (!enabled_ || info.origin != event::Origin::Local || !send_) return;
    const auto* type = registry_.find(std::type_index(payload.type()));
    if (!type) return;  // unregistered events are local by definition
    const auto wanted = role_ == Role::Server ? event::Route::ToClients : event::Route::ToServer;
    if (type->route != wanted) return;

    Message out;
    out.type = msg::Event;
    out.fields = {std::to_string(localSource_ ? localSource_() : 0), std::to_string(++nextSeq_),
                  std::to_string(info.timestamp), type->name};
    for (auto& token : type->serialize(payload)) out.fields.push_back(std::move(token));
    send_(out);
    std::lock_guard<std::mutex> lock(m_);
    ++stats_.sent;
}

// ---- inbound -------------------------------------------------------------------

void NetworkEventBridge::receive(uint32_t from, const Message& message) {
    std::lock_guard<std::mutex> lock(m_);
    if (inbox_.size() >= kMaxInbox) { ++stats_.rejected; ++stats_.overflowed; return; }
    inbox_.push_back(Inbound{from, message});
}

bool NetworkEventBridge::seenBefore(uint32_t source, uint64_t seq) {
    const auto key = std::make_pair(source, seq);
    std::lock_guard<std::mutex> lock(m_);
    if (!seen_.insert(key).second) return true;
    seenOrder_.push_back(key);
    if (seenOrder_.size() > kMaxRemembered) {
        seen_.erase(seenOrder_.front());
        seenOrder_.pop_front();
    }
    return false;
}

void NetworkEventBridge::pump() {
    std::deque<Inbound> batch;
    {
        std::lock_guard<std::mutex> lock(m_);
        batch.swap(inbox_);
    }
    for (const auto& inbound : batch) accept(inbound);
}

void NetworkEventBridge::accept(const Inbound& inbound) {
    const Message& m = inbound.message;
    auto reject = [&] { std::lock_guard<std::mutex> lock(m_); ++stats_.rejected; };

    // fields: source seq timestamp name payload...
    uint32_t source = 0;
    uint64_t seq = 0;
    int64_t timestamp = 0;
    if (m.type != msg::Event || m.fields.size() < 4 || !parse(m.fields[0], source) ||
        !parse(m.fields[1], seq) || !parse(m.fields[2], timestamp) || seq == 0) {
        return reject();
    }
    const std::string& name = m.fields[3];
    const auto* type = registry_.find(name);
    if (!type) return reject();

    if (role_ == Role::Server) {
        // A client may only speak as itself and only raise ToServer events.
        if (source != inbound.from || type->route != event::Route::ToServer) return reject();
    } else {
        if (type->route != event::Route::ToClients) return reject();
        if (localSource_ && source == localSource_() && source != 0) return;  // our own echo
    }
    if (seenBefore(source, seq)) {
        std::lock_guard<std::mutex> lock(m_);
        ++stats_.duplicates;
        return;
    }

    const std::vector<std::string> tokens(m.fields.begin() + 4, m.fields.end());
    auto payload = registry_.deserialize(name, tokens);
    if (!payload) return reject();
    if (role_ == Role::Server && type->authorize && !type->authorize(*payload, source)) {
        std::lock_guard<std::mutex> lock(m_);
        ++stats_.unauthorized;
        ++stats_.rejected;
        return;
    }

    event::EventInfo meta;
    meta.origin = event::Origin::Remote;
    meta.source = source;
    meta.seq = seq;
    meta.timestamp = timestamp;  // the sender's time, kept as metadata; delivery is at local "now"
    if (events_.enqueueErased(std::move(*payload), -1, meta)) {
        std::lock_guard<std::mutex> lock(m_);
        ++stats_.received;
    }
}

} // namespace engine::net
