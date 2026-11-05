#include "engine/event/EventManager.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using engine::event::EventManager;
using engine::event::Priority;
using engine::time::ManualClock;
using engine::time::Timeline;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Message { std::string text; };
struct Death { int player; int spawn; };
struct Spawn { int player; int destination; };

void ordersReadyEventsAndOwnsTheirValues() {
    ManualClock clock;
    Timeline timeline(clock, 1000);
    EventManager events(timeline);
    std::vector<std::string> received;
    events.subscribe<Message>([&](const Message& message) {
        received.push_back(message.text);
    });

    Message first{"first"};
    events.scheduleAt(first, 2);
    first.text = "edited after scheduling";
    events.scheduleAt(Message{"second"}, 2);
    events.scheduleAt(Message{"high"}, 2, Priority::High);
    events.scheduleAt(Message{"earlier low"}, 1, Priority::Low);
    events.scheduleAt(Message{"future high"}, 3, Priority::High);
    require(events.dispatchDue() == 0 && received.empty(), "future events ran early");

    clock.advance(2000);
    require(events.dispatchDue() == 4, "wrong number of due events");
    require(received == std::vector<std::string>{"earlier low", "high", "first", "second"},
            "due time, priority, FIFO, or owned payload contract failed");

    timeline.pause();
    clock.advance(1000);
    require(events.dispatchDue() == 0, "future event ran on a paused timeline");
    timeline.unpause();
    clock.advance(1000);
    require(events.dispatchDue() == 1 && received.back() == "future high",
            "future event was not delivered once its timeline reached the due time");
}

void deliversFollowUpsThroughTheQueue() {
    ManualClock clock;
    Timeline timeline(clock);
    EventManager events(timeline);
    int spawn = 0;
    events.subscribe<Spawn>([&](const Spawn& event) {
        require(event.player == 7, "spawn received the wrong player");
        spawn = event.destination;
    });
    events.subscribe<Death>([&](const Death& event) {
        clock.advance(1);
        events.raise(Spawn{event.player, event.spawn});
        require(spawn == 0, "raising a follow-up invoked its handler inline");
    });
    events.raise(Death{7, 4});
    require(spawn == 0, "raising death invoked its handler inline");
    require(events.dispatchDue() == 2 && spawn == 4,
            "death did not queue a typed spawn for the same dispatch pass");
}

void changingSubscriptionsAffectsLaterDeliveries() {
    ManualClock clock;
    Timeline timeline(clock);
    EventManager events(timeline);
    std::vector<std::string> received;
    EventManager::SubscriptionId original = 0;
    original = events.subscribe<Message>([&](const Message& message) {
        require(events.unsubscribe(original), "active subscription could not remove itself");
        received.push_back("original " + message.text);
        events.subscribe<Message>([&](const Message& next) {
            received.push_back("new " + next.text);
        });
    });
    events.raise(Message{"one"});
    events.raise(Message{"two"});
    events.dispatchDue();
    require(received == std::vector<std::string>{"original one", "new two"},
            "changes to registration affected the wrong event");
}

void budgetLeavesFollowUpsForTheNextPass() {
    ManualClock clock;
    Timeline timeline(clock);
    EventManager events(timeline);
    int calls = 0;
    events.subscribe<Message>([&](const Message&) {
        if (++calls < 4) events.raise(Message{"follow-up"});
    });
    events.raise(Message{"start"});
    require(events.dispatchDue(2) == 2 && calls == 2, "dispatch exceeded its event budget");
    require(events.dispatchDue() == 2 && calls == 4, "dispatch lost a queued follow-up");
}

void dispatchCanResumeAfterAHandlerThrows() {
    ManualClock clock;
    Timeline timeline(clock);
    EventManager events(timeline);
    const auto bad = events.subscribe<Message>([&](const Message&) {
        events.dispatchDue();
    });
    int spawns = 0;
    events.subscribe<Spawn>([&](const Spawn&) { ++spawns; });
    events.raise(Message{"recursive dispatch"});
    events.raise(Spawn{7, 4});
    bool rejected = false;
    try {
        events.dispatchDue();
    } catch (const std::logic_error&) {
        rejected = true;
    }
    require(rejected && spawns == 0, "recursive dispatch did not stop the failing pass");
    events.unsubscribe(bad);
    require(events.dispatchDue() == 1 && spawns == 1,
            "failed delivery prevented dispatching the remaining queue");
}

} // namespace

int main() {
    try {
        ordersReadyEventsAndOwnsTheirValues();
        deliversFollowUpsThroughTheQueue();
        changingSubscriptionsAffectsLaterDeliveries();
        budgetLeavesFollowUpsForTheNextPass();
        dispatchCanResumeAfterAHandlerThrows();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
