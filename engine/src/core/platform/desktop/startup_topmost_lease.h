#pragma once

#include <functional>
#include <optional>

namespace leisure::detail {

// Windows may deny a background launcher's foreground request.  A startup
// topmost lease keeps the already-presented main surface above the old
// foreground window until ownership of the foreground is observable.  It is
// deliberately distinct from the application's persistent always-on-top
// preference.
struct StartupTopmostLeaseState {
    bool logical_always_on_top = false;
    bool lease_active = false;
    bool focus_request_attempted = false;
    std::optional<bool> effective_topmost;
};

enum class StartupTopmostLeaseLifecycle {
    Visible,
    Hidden,
    DesktopTransition,
    Minimized,
    Shutdown,
};

struct StartupTopmostLeaseOperations {
    std::function<bool(bool)> set_effective_topmost;
    std::function<std::optional<bool>()> read_effective_topmost;
    std::function<bool()> flush_compositor;
    std::function<bool()> is_owned_foreground;
    std::function<void()> request_foreground_once;
};

inline bool ReadStartupEffectiveTopmost(
    StartupTopmostLeaseState& state,
    const StartupTopmostLeaseOperations& operations,
    bool expected) {
    if (!operations.read_effective_topmost) return false;
    state.effective_topmost = operations.read_effective_topmost();
    return state.effective_topmost && *state.effective_topmost == expected;
}

inline bool ApplyStartupEffectiveTopmost(
    StartupTopmostLeaseState& state, bool desired,
    bool preserve_lease_on_demotion_failure,
    const StartupTopmostLeaseOperations& operations) {
    if (ReadStartupEffectiveTopmost(state, operations, desired)) return true;
    const auto apply_and_verify = [&](bool value) {
        if (!operations.set_effective_topmost ||
            !operations.set_effective_topmost(value) ||
            !operations.flush_compositor ||
            !operations.flush_compositor()) {
            return false;
        }
        return ReadStartupEffectiveTopmost(state, operations, value);
    };
    if (apply_and_verify(desired)) return true;

    // A failed demotion must never strand the protected window below the old
    // foreground surface.  Re-promote and verify before reporting failure;
    // the lease remains active so a later event-pump pass can retry safely.
    if (!desired && preserve_lease_on_demotion_failure) {
        (void)apply_and_verify(true);
    }
    return false;
}

inline bool ReleaseStartupTopmostLease(
    StartupTopmostLeaseState& state,
    const StartupTopmostLeaseOperations& operations) {
    if (!state.lease_active) {
        return ApplyStartupEffectiveTopmost(
            state, state.logical_always_on_top, false, operations);
    }
    if (state.logical_always_on_top) {
        if (!ApplyStartupEffectiveTopmost(state, true, false, operations)) {
            return false;
        }
        state.lease_active = false;
        return true;
    }
    if (!ApplyStartupEffectiveTopmost(state, false, true, operations)) {
        return false;
    }
    state.lease_active = false;
    return true;
}

inline bool MaintainStartupTopmostLease(
    StartupTopmostLeaseState& state,
    StartupTopmostLeaseLifecycle lifecycle,
    const StartupTopmostLeaseOperations& operations) {
    if (!state.lease_active) {
        return ApplyStartupEffectiveTopmost(
            state, state.logical_always_on_top, false, operations);
    }

    if (state.logical_always_on_top) {
        return ReleaseStartupTopmostLease(state, operations);
    }

    const bool explicit_release =
        lifecycle != StartupTopmostLeaseLifecycle::Visible;
    const bool owned_foreground =
        operations.is_owned_foreground && operations.is_owned_foreground();
    if (explicit_release || owned_foreground) {
        return ReleaseStartupTopmostLease(state, operations);
    }

    // Foreground ownership may be denied indefinitely.  There is no timeout:
    // every event-pump pass verifies the protective effective topmost state.
    return ApplyStartupEffectiveTopmost(state, true, false, operations);
}

inline bool AdoptStartupTopmostLease(
    StartupTopmostLeaseState& state, bool allow_focus_request,
    StartupTopmostLeaseLifecycle lifecycle,
    const StartupTopmostLeaseOperations& operations) {
    if (lifecycle != StartupTopmostLeaseLifecycle::Visible) return false;
    const bool newly_adopted = !state.lease_active;
    state.lease_active = true;
    if (!ApplyStartupEffectiveTopmost(state, true, false, operations)) {
        return false;
    }

    // Normal windows receive one best-effort foreground request at adoption.
    // NeverActivate passes allow_focus_request=false and never enters here.
    const bool already_owned_foreground =
        operations.is_owned_foreground && operations.is_owned_foreground();
    if (newly_adopted && allow_focus_request &&
        !state.focus_request_attempted && !already_owned_foreground) {
        state.focus_request_attempted = true;
        if (operations.request_foreground_once) {
            operations.request_foreground_once();
        }
    }
    // Do not demote in the adoption transaction, even if the foreground
    // request is granted synchronously. The application still has to perform
    // its final visibility/topmost readback before declaring the cover
    // handoff complete. The next event-pump pass owns the first eligible
    // demotion.
    return true;
}

inline bool SetStartupLogicalAlwaysOnTop(
    StartupTopmostLeaseState& state, bool requested,
    const StartupTopmostLeaseOperations& operations) {
    const bool previous = state.logical_always_on_top;
    if (requested == previous) {
        return ApplyStartupEffectiveTopmost(
            state, requested || state.lease_active,
            state.lease_active && !requested, operations);
    }

    state.logical_always_on_top = requested;
    if (requested && state.lease_active) {
        // Transfer ownership of the existing native topmost state from the
        // temporary startup lease to the persistent application preference.
        if (ApplyStartupEffectiveTopmost(state, true, false, operations)) {
            state.lease_active = false;
            return true;
        }
    } else if (ApplyStartupEffectiveTopmost(
                   state, requested || state.lease_active,
                   state.lease_active && !requested, operations)) {
        return true;
    }

    state.logical_always_on_top = previous;
    (void)ApplyStartupEffectiveTopmost(
        state, previous || state.lease_active,
        state.lease_active && !previous, operations);
    return false;
}

}  // namespace leisure::detail
