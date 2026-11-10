#include "RelicRunNetwork.hpp"
#include <cmath>

namespace raghav_game {
using namespace engine::event;
using namespace engine::net;
using namespace engine::object;

void registerRunNetworkEvents(EventTypeRegistry& r) {
    r.add<SwitchRequest>(
        "RelicRun.SwitchRequest", Route::ToServer, Role::Cause,
        [](FieldWriter& w, const SwitchRequest& e) {
            w.put("actor", e.actor).put("target", e.target);
        },
        [](const FieldReader& f) {
            const auto actor = f.u64("actor"), target = f.u64("target");
            if (actor > UINT32_MAX || target > UINT32_MAX) {
                throw std::invalid_argument("Switch id overflow");
            }
            return SwitchRequest{static_cast<uint32_t>(actor), static_cast<uint32_t>(target)};
        });
    r.authorize<SwitchRequest>(
        [](const SwitchRequest& e, uint32_t source) { return e.actor == source && source != 0; });
    r.add<GateOpened>(
        "RelicRun.GateOpened", Route::ToClients, Role::Effect,
        [](FieldWriter& w, const GateOpened& e) { w.put("revision", e.revision); },
        [](const FieldReader& f) {
            const auto revision = f.u64("revision");
            if (revision != 1) {
                throw std::invalid_argument("Unknown gate revision");
            }
            return GateOpened{revision};
        });
}

RelicRunNetwork::RelicRunNetwork(RelicRunWorld& world, engine::time::Timeline& time, Sender send)
    : world_(world), time_(time),
      bridge_(world.events(), registry_, NetworkEventBridge::Role::Client, std::move(send),
              [this] { return id_; }) {
    registerRunNetworkEvents(registry_);
    world_.setNetworked(true);
    touched_ = world_.events().subscribe<SwitchTouched>([this](const auto&) { pending_ = true; });
}

RelicRunNetwork::~RelicRunNetwork() {
    world_.events().unsubscribe(touched_);
}

void RelicRunNetwork::applyBaseline(const EntityState& state) {
    if (state.id != kGateNetworkId || state.kind != EntityKind::Object) {
        return;
    }
    try {
        const FieldReader fields({state.extra});
        const auto revision = fields.u64("revision");
        if (revision == 1 && !world_.gateOpen()) {
            world_.events().raise(GateOpened{revision});
        }
    } catch (const std::invalid_argument&) {
        // Keep the last accepted state when a baseline is malformed.
    }
}

void RelicRunNetwork::pump() {
    bridge_.pump();
    world_.events().dispatchDue();
    if (world_.gateOpen()) {
        pending_ = false;
        return;
    }
    const auto now = time_.getTime();
    if (pending_ && id_ && now - lastRequest_ >= kRequestIntervalUs) {
        lastRequest_ = now;
        world_.events().raise(SwitchRequest{id_, kSwitchNetworkId});
        world_.events().dispatchDue();
    }
}

RelicRunGateAuthority::RelicRunGateAuthority(Sender publish)
    : bridge_(events_, registry_, NetworkEventBridge::Role::Server, std::move(publish),
              [] { return 0u; }) {
    registerRunNetworkEvents(registry_);
    events_.subscribe<SwitchRequest>([this](const SwitchRequest& e) {
        const auto* info = events_.currentInfo();
        if (revision_ || opening_ || !info || info->origin != Origin::Remote ||
            info->source != e.actor || e.target != kSwitchNetworkId) {
            return;
        }
        for (const auto& p : players_) {
            if (p.id == e.actor && p.kind == EntityKind::Player) {
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || p.width != 48 || p.height != 64) {
                    return;
                }
                if (overlaps(Transform{p.x, p.y, p.width, p.height}, kSwitchBounds)) {
                    opening_ = true; // multiple due requests may precede the follow-up event
                    events_.raise(GateOpened{1}, Priority::High);
                }
                return;
            }
        }
    });
    events_.subscribe<GateOpened>([this](const GateOpened& e) {
        revision_ = e.revision;
        opening_ = false;
    });
}

EntityState RelicRunGateAuthority::tick(const std::vector<EntityState>& players) {
    players_ = players;
    bridge_.pump();
    events_.dispatchDue();
    EntityState state;
    state.id = kGateNetworkId;
    state.kind = EntityKind::Object;
    state.width = state.height = 1;
    state.extra = "revision=" + std::to_string(revision_);
    return state;
}
} // namespace raghav_game
