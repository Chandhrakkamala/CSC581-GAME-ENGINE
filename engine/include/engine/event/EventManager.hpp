#pragma once

#include "engine/time/Timeline.hpp"

#include <any>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <typeindex>
#include <utility>

namespace engine::event {

enum class Priority : std::uint8_t { Low, Normal, High };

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
        queue_.emplace(QueueKey{dueTime, -static_cast<int>(priority), nextEvent_++},
                       std::any(std::in_place_type<Event>, std::move_if_noexcept(event)));
    }

    // Sample time once and order ready events by due time, descending
    // priority, then insertion order. Return the number of events consumed.
    // Ready events beyond the budget stay queued. Recursive dispatch throws.
    std::size_t dispatchDue(std::size_t maxEvents = 1024);

private:
    using Handler = std::function<void(const std::any&)>;
    using QueueKey = std::tuple<std::int64_t, int, std::uint64_t>;

    struct Subscription {
        std::type_index type;
        std::shared_ptr<Handler> handler;
    };

    void deliver(const std::any& payload);

    time::Timeline& timeline_;
    std::map<SubscriptionId, Subscription> subscriptions_;
    std::map<QueueKey, std::any> queue_;
    std::optional<std::int64_t> dispatchTime_;
    SubscriptionId nextSubscription_ = 1;
    std::uint64_t nextEvent_ = 0;
};

} // namespace engine::event
