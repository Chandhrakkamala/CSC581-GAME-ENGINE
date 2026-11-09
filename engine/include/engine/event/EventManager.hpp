#pragma once

#include "engine/time/Timeline.hpp"

#include <any>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <typeindex>
#include <utility>

namespace engine::event {

enum class Priority : std::uint8_t { Low, Normal, High };

// ---- Milestone 4 additions (everything below marked NEW) -------------------
// NEW. Where an event came from. Networking, recording and playback use this
// to avoid echoing, re-recording and double-applying events.
//   Local   raised by this machine's game code or handlers
//   Remote  arrived over the network (NetworkEventBridge)
//   Replay  re-injected by ReplayController during playback
enum class Origin : std::uint8_t { Local, Remote, Replay };

// NEW. Metadata that travels with a queued event. Handlers see it through
// EventManager::currentInfo(); observers receive it as an argument.
struct EventInfo {
    Origin origin = Origin::Local;
    std::uint32_t source = 0;      // machine that raised it (0 = server)
    std::uint64_t seq = 0;         // per-source sequence number (0 = unassigned)
    std::int64_t timestamp = 0;    // Timeline time at the originating machine
    std::int64_t due = 0;          // Timeline time it became deliverable here
    Priority priority = Priority::Normal;
};

// All operations belong to one simulation thread. The supplied Timeline
// must outlive the manager.
class EventManager {
public:
    using SubscriptionId = std::uint64_t;

    explicit EventManager(time::Timeline& timeline) : timeline_(timeline) {}
    EventManager(const EventManager&) = delete;
    EventManager& operator=(const EventManager&) = delete;

    // IDs are scoped to this manager. Unsubscribe before a handler's
    // captured references expire. Callbacks borrow the payload for the call.
    template<class Event>
    SubscriptionId subscribe(std::function<void(const Event&)> handler) {
        if (!handler) throw std::invalid_argument("Event handler must be callable");
        const auto id = nextSubscription_++;
        auto invoke = [handler = std::move(handler)](const std::any& payload) {
            handler(std::any_cast<const Event&>(payload));
        };
        subscriptions_.emplace(id, Subscription{
            typeid(Event), std::make_shared<Handler>(std::move(invoke))
        });
        return id;
    }

    bool unsubscribe(SubscriptionId id);

    // A follow-up raised inside a handler uses the active dispatch cutoff
    // and is eligible during the same pass.
    template<class Event>
    void raise(Event event, Priority priority = Priority::Normal) {
        scheduleAt(std::move_if_noexcept(event),
                   dispatchTime_ ? *dispatchTime_ : timeline_.getTime(), priority);
    }

    // dueTime uses the supplied Timeline's units. Payloads must be copy
    // constructible. Prefer owned data such as IDs over borrowed references.
    template<class Event>
    void scheduleAt(Event event, std::int64_t dueTime,
                    Priority priority = Priority::Normal) {
        EventInfo meta;
        meta.priority = priority;
        meta.timestamp = timeline_.getTime();
        enqueueErased(std::any(std::in_place_type<Event>, std::move_if_noexcept(event)),
                      dueTime, meta);
    }

    // Sample time once and order ready events by due time, descending
    // priority, then insertion order. Return the number of events consumed.
    // Ready events beyond the budget stay queued. Recursive dispatch throws.
    std::size_t dispatchDue(std::size_t maxEvents = 1024);

    // ---- NEW: type-erased enqueue ------------------------------------------
    // For code that only holds a std::any (network receive, replay playback).
    // `dueTime` < 0 means "now" (or the active dispatch cutoff). meta.priority,
    // origin, source, seq and timestamp are kept. Returns false when the admit
    // filter rejected the event (it is then not queued).
    bool enqueueErased(std::any payload, std::int64_t dueTime, EventInfo meta);

    // ---- NEW: admit filter -------------------------------------------------
    // Called for every event entering the queue. Returning false drops it.
    // ReplayController uses this to silence live input while a replay plays.
    using AdmitFilter = std::function<bool(const std::type_index&, Origin)>;
    void setAdmitFilter(AdmitFilter filter) { admit_ = std::move(filter); }

    // ---- NEW: dispatch observers -------------------------------------------
    // Called after every handler of an event has run, once per event, in
    // registration order. Used by NetworkEventBridge and ReplayController.
    // Unlike subscribe<T>() an observer sees all event types.
    using Observer = std::function<void(const std::any&, const EventInfo&)>;
    SubscriptionId addObserver(Observer observer);
    bool removeObserver(SubscriptionId id);

    // NEW: drop already-queued events for which `drop` returns true. Returns the
    // number removed. ReplayController uses it so live events queued before a
    // playback starts are not delivered during it.
    using DropPredicate = std::function<bool(const std::type_index&, const EventInfo&)>;
    std::size_t discardIf(const DropPredicate& drop);

    // NEW: metadata of the event being delivered; nullptr outside dispatch.
    const EventInfo* currentInfo() const { return current_ ? &*current_ : nullptr; }

    time::Timeline& timeline() { return timeline_; }
    std::size_t pending() const { return queue_.size(); }

private:
    using Handler = std::function<void(const std::any&)>;
    using QueueKey = std::tuple<std::int64_t, int, std::uint64_t>;

    struct Subscription {
        std::type_index type;
        std::shared_ptr<Handler> handler;
    };

    struct Queued {
        std::any payload;
        EventInfo info;
    };

    void deliver(const Queued& event);

    time::Timeline& timeline_;
    std::map<SubscriptionId, Subscription> subscriptions_;
    std::map<SubscriptionId, std::shared_ptr<Observer>> observers_;
    std::map<QueueKey, Queued> queue_;
    AdmitFilter admit_;
    std::optional<EventInfo> current_;
    std::optional<std::int64_t> dispatchTime_;
    SubscriptionId nextSubscription_ = 1;
    std::uint64_t nextEvent_ = 0;
};

} // namespace engine::event
