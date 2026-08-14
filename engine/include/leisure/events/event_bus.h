#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "leisure/core/type_token.h"

namespace leisure {

struct EventTypeDomain;
using EventTypeId = TypeToken;

/** Returns the process-local runtime identity for an event value type. */
template <typename Event>
EventTypeId GetEventTypeId() noexcept {
    return GetTypeToken<EventTypeDomain, Event>();
}

/** Move-only RAII token that unsubscribes its listener on destruction. */
class EventSubscription {
public:
    EventSubscription() = default;
    EventSubscription(const EventSubscription&) = delete;
    EventSubscription& operator=(const EventSubscription&) = delete;

    EventSubscription(EventSubscription&& other) noexcept
        : unsubscribe_(std::move(other.unsubscribe_)) {
        other.unsubscribe_ = {};
    }

    EventSubscription& operator=(EventSubscription&& other) noexcept {
        if (this != &other) {
            Reset();
            unsubscribe_ = std::move(other.unsubscribe_);
            other.unsubscribe_ = {};
        }
        return *this;
    }

    ~EventSubscription() { Reset(); }

    /** Unsubscribes immediately; safe to call more than once. */
    void Reset() {
        if (unsubscribe_) {
            auto unsubscribe = std::move(unsubscribe_);
            unsubscribe();
        }
    }

    /** Returns whether this token still owns a subscription. */
    explicit operator bool() const { return static_cast<bool>(unsubscribe_); }

private:
    friend class EventBus;

    explicit EventSubscription(std::function<void()> unsubscribe)
        : unsubscribe_(std::move(unsubscribe)) {
    }

    std::function<void()> unsubscribe_;
};

/**
 * @brief Synchronous, typed event dispatcher.
 *
 * Event handlers run on the thread that calls Publish. Listener snapshots are
 * copied before dispatch, so subscribing or unsubscribing inside a callback is
 * safe and affects the next publication.
 */
class EventBus {
public:
    /** Creates an empty dispatcher with shared subscription state. */
    EventBus() : state_(std::make_shared<State>()) {}

    /** Registers a typed listener and returns its RAII subscription token. */
    template <typename Event>
    EventSubscription Subscribe(std::function<void(const Event&)> callback) {
        if (!callback) {
            return {};
        }

        const EventTypeId event_type = GetEventTypeId<Event>();
        uint64_t listener_id = 0;
        {
            std::scoped_lock lock(state_->mutex);
            listener_id = state_->next_listener_id++;
            state_->listeners[event_type].push_back(Listener{
                .id = listener_id,
                .callback = [callback = std::move(callback)](const void* event) {
                    callback(*static_cast<const Event*>(event));
                },
            });
        }

        std::weak_ptr<State> weak_state = state_;
        return EventSubscription(
            [weak_state, event_type, listener_id]() {
                const auto state = weak_state.lock();
                if (!state) {
                    return;
                }
                std::scoped_lock lock(state->mutex);
                auto type_it = state->listeners.find(event_type);
                if (type_it == state->listeners.end()) {
                    return;
                }
                auto& listeners = type_it->second;
                std::erase_if(listeners, [listener_id](const Listener& listener) {
                    return listener.id == listener_id;
                });
                if (listeners.empty()) {
                    state->listeners.erase(type_it);
                }
            });
    }

    template <typename Event, typename Callback>
    EventSubscription Subscribe(Callback&& callback) {
        return Subscribe<Event>(
            std::function<void(const Event&)>(std::forward<Callback>(callback)));
    }

    /** Publishes synchronously to a snapshot of matching listeners. */
    template <typename Event>
    void Publish(const Event& event) const {
        std::vector<Listener> listeners;
        {
            std::scoped_lock lock(state_->mutex);
            const auto it = state_->listeners.find(GetEventTypeId<Event>());
            if (it == state_->listeners.end()) {
                return;
            }
            listeners = it->second;
        }

        for (const Listener& listener : listeners) {
            listener.callback(&event);
        }
    }

    /** Removes all listeners for all event types. */
    void Clear() {
        std::scoped_lock lock(state_->mutex);
        state_->listeners.clear();
    }

private:
    struct Listener {
        uint64_t id = 0;
        std::function<void(const void*)> callback;
    };

    struct State {
        std::mutex mutex;
        uint64_t next_listener_id = 1;
        std::unordered_map<EventTypeId, std::vector<Listener>> listeners;
    };

    std::shared_ptr<State> state_;
};

}  // namespace leisure
