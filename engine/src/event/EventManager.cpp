#include "engine/event/EventManager.hpp"

#include <vector>

namespace engine::event {

bool EventManager::unsubscribe(SubscriptionId id) {
    return subscriptions_.erase(id) != 0;
}

EventManager::SubscriptionId EventManager::addObserver(Observer observer) {
    if (!observer) throw std::invalid_argument("Event observer must be callable");
    const auto id = nextSubscription_++;
    observers_.emplace(id, std::make_shared<Observer>(std::move(observer)));
    return id;
}

bool EventManager::removeObserver(SubscriptionId id) {
    return observers_.erase(id) != 0;
}

bool EventManager::enqueueErased(std::any payload, std::int64_t dueTime, EventInfo meta) {
    if (!payload.has_value()) throw std::invalid_argument("Event payload is empty");
    if (admit_ && !admit_(std::type_index(payload.type()), meta.origin)) return false;
    if (dueTime < 0) dueTime = dispatchTime_ ? *dispatchTime_ : timeline_.getTime();
    meta.due = dueTime;
    queue_.emplace(QueueKey{dueTime, -static_cast<int>(meta.priority), nextEvent_++},
                   Queued{std::move(payload), meta});
    return true;
}

std::size_t EventManager::discardIf(const DropPredicate& drop) {
    std::size_t removed = 0;
    for (auto it = queue_.begin(); it != queue_.end();) {
        if (drop(std::type_index(it->second.payload.type()), it->second.info)) {
            it = queue_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

std::size_t EventManager::dispatchDue(std::size_t maxEvents) {
    if (dispatchTime_) throw std::logic_error("Event dispatch cannot be recursive");
    dispatchTime_ = timeline_.getTime();
    std::size_t dispatched = 0;
    try {
        while (dispatched < maxEvents && !queue_.empty() &&
               std::get<0>(queue_.begin()->first) <= *dispatchTime_) {
            auto event = queue_.extract(queue_.begin());
            deliver(event.mapped());
            ++dispatched;
        }
    } catch (...) {
        dispatchTime_.reset();
        current_.reset();
        throw;
    }
    dispatchTime_.reset();
    return dispatched;
}

void EventManager::deliver(const Queued& event) {
    current_ = event.info;
    std::vector<SubscriptionId> recipients;
    const std::type_index type = event.payload.type();
    for (const auto& [id, subscription] : subscriptions_) {
        if (subscription.type == type) recipients.push_back(id);
    }

    // Recheck subscriptions after each callback. A callback can unregister
    // itself, so keep its callable alive until the invocation returns.
    for (const auto id : recipients) {
        const auto it = subscriptions_.find(id);
        if (it != subscriptions_.end()) {
            auto handler = it->second.handler;
            (*handler)(event.payload);
        }
    }

    // NEW: observers run after the handlers, so a recorder sees what happened.
    std::vector<SubscriptionId> watchers;
    for (const auto& entry : observers_) watchers.push_back(entry.first);
    for (const auto id : watchers) {
        const auto it = observers_.find(id);
        if (it != observers_.end()) {
            auto observer = it->second;
            (*observer)(event.payload, event.info);
        }
    }
    current_.reset();
}

} // namespace engine::event
