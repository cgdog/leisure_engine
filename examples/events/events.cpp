#include <leisure/events/event_bus.h>

#include <leisure/core/logger.h>

#include <string>

using namespace leisure;

namespace {

struct ScoreChangedEvent {
    int old_score = 0;
    int new_score = 0;
};

struct MessageEvent {
    std::string message;
};

}  // namespace

int main() {
    EventBus events;

    auto score_subscription =
        events.Subscribe<ScoreChangedEvent>([](const ScoreChangedEvent& event) {
            LOG_INFO("Score changed: {} -> {}", event.old_score,
                        event.new_score);
        });
    auto message_subscription =
        events.Subscribe<MessageEvent>([](const MessageEvent& event) {
            LOG_INFO("Message: {}", event.message);
        });

    events.Publish(ScoreChangedEvent{.old_score = 0, .new_score = 10});
    events.Publish(MessageEvent{.message = "typed event delivered"});

    score_subscription.Reset();
    events.Publish(ScoreChangedEvent{.old_score = 10, .new_score = 20});
    events.Publish(MessageEvent{.message = "score listener is now detached"});

    return 0;
}
