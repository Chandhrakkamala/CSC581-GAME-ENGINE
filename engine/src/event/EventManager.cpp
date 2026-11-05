#include "engine/event/EventManager.hpp"

#include <vector>

namespace engine::event {

bool EventManager::unsubscribe(SubscriptionId id) {
    return subscriptions_.erase(id) != 0;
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
        throw;
    }
    dispatchTime_.reset();
    return dispatched;
}

void EventManager::deliver(const std::any& payload) {
    std::vector<SubscriptionId> recipients;
    const std::type_index type = payload.type();
    for (const auto& [id, subscription] : subscriptions_) {
        if (subscription.type == type) recipients.push_back(id);
    }

    // Recheck subscriptions after each callback. A callback can unregister
    // itself, so keep its callable alive until the invocation returns.
    for (const auto id : recipients) {
        const auto it = subscriptions_.find(id);
        if (it != subscriptions_.end()) {
            auto handler = it->second.handler;
            (*handler)(payload);
        }
    }
}

} // namespace engine::event
