#pragma once
#include "RelicRunWorld.hpp"
#include "engine/net/NetworkEventBridge.hpp"
#include "engine/net/Protocol.hpp"

namespace raghav_game {
void registerRunNetworkEvents(engine::event::EventTypeRegistry& registry);

class RelicRunNetwork {
public:
    using Sender = engine::net::NetworkEventBridge::Sender;
    RelicRunNetwork(RelicRunWorld& world, engine::time::Timeline& realMicroseconds, Sender send);
    ~RelicRunNetwork();

    void assignPlayer(std::uint32_t id) { id_ = id; }

    void receive(const engine::net::Message& message) { bridge_.receive(0, message); }

    void applyBaseline(const engine::net::EntityState& state);
    void pump();

private:
    static constexpr std::int64_t kRequestIntervalUs = 250'000;
    RelicRunWorld& world_;
    engine::time::Timeline& time_;
    engine::event::EventTypeRegistry registry_;
    std::uint32_t id_ = 0;
    engine::net::NetworkEventBridge bridge_;
    engine::event::EventManager::SubscriptionId touched_;
    bool pending_ = false;
    std::int64_t lastRequest_ = -kRequestIntervalUs;
};

class RelicRunGateAuthority {
public:
    using Sender = engine::net::NetworkEventBridge::Sender;
    explicit RelicRunGateAuthority(Sender publish);

    void receive(std::uint32_t source, const engine::net::Message& message) {
        bridge_.receive(source, message);
    }

    engine::net::EntityState tick(const std::vector<engine::net::EntityState>& players);

    std::uint64_t revision() const { return revision_; }

private:
    engine::time::Timeline time_{engine::time::systemClock(), 1000};
    engine::event::EventManager events_{time_};
    engine::event::EventTypeRegistry registry_;
    engine::net::NetworkEventBridge bridge_;
    std::vector<engine::net::EntityState> players_;
    std::uint64_t revision_ = 0;
    bool opening_ = false;
};
} // namespace raghav_game
