#pragma once

#include <cstdint>
#include <optional>

namespace leisure::detail {

constexpr uint32_t kDwmCloakedByApplication = 0x00000001u;

struct WindowRevealCloakState {
    bool owns_app_cloak = false;
    bool prepared = false;
    bool exposure_armed = false;
};

enum class WindowRevealCloakError {
    None,
    InvalidState,
    InitialCloakStateUnavailable,
    InitialAppCloakAlreadySet,
    EnableAppCloakFailed,
    AppCloakVerificationFailed,
    NativeShowFailed,
    CompositorFlushFailed,
    NativeVisibilityVerificationFailed,
    DisableAppCloakFailed,
    ArmVerificationFailed,
    RevealVerificationFailed,
    EnsureAppCloakForCleanupFailed,
    NativeHideFailed,
    CleanupFlushFailed,
    CleanupUncloakFailed,
    CleanupVerificationFailed,
};

constexpr const char* WindowRevealCloakErrorName(
    WindowRevealCloakError error) {
    switch (error) {
    case WindowRevealCloakError::None:
        return "none";
    case WindowRevealCloakError::InvalidState:
        return "invalid state";
    case WindowRevealCloakError::InitialCloakStateUnavailable:
        return "initial cloak state unavailable";
    case WindowRevealCloakError::InitialAppCloakAlreadySet:
        return "application cloak already set";
    case WindowRevealCloakError::EnableAppCloakFailed:
        return "enable application cloak failed";
    case WindowRevealCloakError::AppCloakVerificationFailed:
        return "application cloak verification failed";
    case WindowRevealCloakError::NativeShowFailed:
        return "native show failed";
    case WindowRevealCloakError::CompositorFlushFailed:
        return "compositor flush failed";
    case WindowRevealCloakError::NativeVisibilityVerificationFailed:
        return "native visibility verification failed";
    case WindowRevealCloakError::DisableAppCloakFailed:
        return "disable application cloak failed";
    case WindowRevealCloakError::ArmVerificationFailed:
        return "armed exposure verification failed";
    case WindowRevealCloakError::RevealVerificationFailed:
        return "reveal verification failed";
    case WindowRevealCloakError::EnsureAppCloakForCleanupFailed:
        return "cleanup application cloak failed";
    case WindowRevealCloakError::NativeHideFailed:
        return "native hide failed";
    case WindowRevealCloakError::CleanupFlushFailed:
        return "cleanup compositor flush failed";
    case WindowRevealCloakError::CleanupUncloakFailed:
        return "cleanup uncloak failed";
    case WindowRevealCloakError::CleanupVerificationFailed:
        return "cleanup verification failed";
    }
    return "unknown";
}

struct WindowRevealCloakResult {
    bool succeeded = false;
    WindowRevealCloakError error = WindowRevealCloakError::None;
    bool cleanup_attempted = false;
    bool cleanup_succeeded = true;
    WindowRevealCloakError cleanup_error = WindowRevealCloakError::None;
};

template <typename ReadCloakReasons, typename SetAppCloak,
          typename ShowNative, typename HideNative, typename IsNativeVisible,
          typename FlushCompositor>
struct WindowRevealCloakOperations {
    ReadCloakReasons read_cloak_reasons;
    SetAppCloak set_app_cloak;
    ShowNative show_native;
    HideNative hide_native;
    IsNativeVisible is_native_visible;
    FlushCompositor flush_compositor;
};

template <typename Operations>
bool HasApplicationCloak(Operations& operations) {
    const std::optional<uint32_t> reasons = operations.read_cloak_reasons();
    return reasons && ((*reasons & kDwmCloakedByApplication) != 0);
}

template <typename Operations>
WindowRevealCloakResult EnsureFirstPresentRevealCleanupCloak(
    WindowRevealCloakState& state, Operations& operations) {
    if (!state.owns_app_cloak && !state.prepared &&
        !state.exposure_armed) {
        return {.succeeded = true};
    }

    // Cleanup must never uncloak a potentially visible window. Re-establish
    // and verify our cloak first, including after a partially failed reveal.
    if (!HasApplicationCloak(operations)) {
        if (!operations.set_app_cloak(true) ||
            !HasApplicationCloak(operations)) {
            return {
                .error =
                    WindowRevealCloakError::EnsureAppCloakForCleanupFailed,
            };
        }
    }
    state.owns_app_cloak = true;
    state.exposure_armed = false;
    return {.succeeded = true};
}

template <typename Operations>
WindowRevealCloakResult CancelFirstPresentRevealCloak(
    WindowRevealCloakState& state, Operations& operations) {
    if (!state.owns_app_cloak && !state.prepared &&
        !state.exposure_armed) {
        return {.succeeded = true};
    }

    const WindowRevealCloakResult ensure =
        EnsureFirstPresentRevealCleanupCloak(state, operations);
    if (!ensure.succeeded) {
        return ensure;
    }

    if (!operations.hide_native() || operations.is_native_visible()) {
        // A second hide attempt handles a transient native style update while
        // the application cloak continues to prevent physical exposure.
        if (!operations.hide_native() || operations.is_native_visible()) {
            return {.error = WindowRevealCloakError::NativeHideFailed};
        }
    }
    if (!operations.flush_compositor()) {
        return {.error = WindowRevealCloakError::CleanupFlushFailed};
    }
    if (!operations.set_app_cloak(false)) {
        return {.error = WindowRevealCloakError::CleanupUncloakFailed};
    }
    const std::optional<uint32_t> reasons = operations.read_cloak_reasons();
    if (!reasons ||
        ((*reasons & kDwmCloakedByApplication) != 0) ||
        operations.is_native_visible()) {
        return {.error = WindowRevealCloakError::CleanupVerificationFailed};
    }

    state = {};
    return {.succeeded = true};
}

template <typename Operations>
WindowRevealCloakResult PrepareFirstPresentRevealCloak(
    WindowRevealCloakState& state, Operations& operations) {
    if (state.owns_app_cloak || state.prepared || state.exposure_armed ||
        operations.is_native_visible()) {
        return {.error = WindowRevealCloakError::InvalidState};
    }
    const std::optional<uint32_t> initial_reasons =
        operations.read_cloak_reasons();
    if (!initial_reasons) {
        return {
            .error = WindowRevealCloakError::InitialCloakStateUnavailable,
        };
    }
    if ((*initial_reasons & kDwmCloakedByApplication) != 0) {
        return {
            .error = WindowRevealCloakError::InitialAppCloakAlreadySet,
        };
    }
    if (!operations.set_app_cloak(true)) {
        return {.error = WindowRevealCloakError::EnableAppCloakFailed};
    }
    state.owns_app_cloak = true;

    const auto fail_with_cleanup = [&](WindowRevealCloakError error) {
        const WindowRevealCloakResult cleanup =
            CancelFirstPresentRevealCloak(state, operations);
        return WindowRevealCloakResult{
            .error = error,
            .cleanup_attempted = true,
            .cleanup_succeeded = cleanup.succeeded,
            .cleanup_error = cleanup.error,
        };
    };

    if (!HasApplicationCloak(operations)) {
        return fail_with_cleanup(
            WindowRevealCloakError::AppCloakVerificationFailed);
    }
    if (!operations.show_native()) {
        return fail_with_cleanup(WindowRevealCloakError::NativeShowFailed);
    }
    if (!operations.flush_compositor()) {
        return fail_with_cleanup(
            WindowRevealCloakError::CompositorFlushFailed);
    }
    if (!operations.is_native_visible()) {
        return fail_with_cleanup(
            WindowRevealCloakError::NativeVisibilityVerificationFailed);
    }
    if (!HasApplicationCloak(operations)) {
        return fail_with_cleanup(
            WindowRevealCloakError::AppCloakVerificationFailed);
    }

    state.prepared = true;
    return {.succeeded = true};
}

template <typename Operations>
WindowRevealCloakResult ArmFirstPresentRevealCloak(
    WindowRevealCloakState& state, Operations& operations) {
    if (!state.owns_app_cloak || !state.prepared ||
        state.exposure_armed ||
        !operations.is_native_visible() ||
        !HasApplicationCloak(operations)) {
        return {.error = WindowRevealCloakError::InvalidState};
    }

    if (!operations.set_app_cloak(false)) {
        // DwmSetWindowAttribute failed, so the verified app cloak remains the
        // physical-visibility barrier. Keep the prepared state for shutdown.
        return {.error = WindowRevealCloakError::DisableAppCloakFailed};
    }
    const std::optional<uint32_t> reasons =
        operations.read_cloak_reasons();
    if (!reasons || *reasons != 0) {
        // Do not enter the arm-to-Present interval unless DWM confirms that
        // no cloak reason remains. Keep the state truthful so Cancel can
        // restore a fail-closed hidden staging state.
        state.owns_app_cloak = HasApplicationCloak(operations);
        return {.error = WindowRevealCloakError::ArmVerificationFailed};
    }
    state.owns_app_cloak = false;
    state.exposure_armed = true;
    return {.succeeded = true};
}

template <typename Operations>
WindowRevealCloakResult CommitFirstPresentRevealCloak(
    WindowRevealCloakState& state, Operations& operations) {
    if (state.owns_app_cloak || !state.prepared ||
        !state.exposure_armed || !operations.is_native_visible()) {
        return {.error = WindowRevealCloakError::InvalidState};
    }

    const auto fail_hidden = [&](WindowRevealCloakError error) {
        WindowRevealCloakResult cleanup{.succeeded = true};
        // Preserve the application cloak as the physical visibility barrier.
        // The outer Engine shutdown path must still roll back deferred shell
        // integrations while cloaked before it performs the final hide and
        // uncloak through CancelFirstPresentRevealCloak.
        if (!HasApplicationCloak(operations)) {
            if (!operations.set_app_cloak(true) ||
                !HasApplicationCloak(operations)) {
                cleanup = {
                    .error = WindowRevealCloakError::
                        EnsureAppCloakForCleanupFailed,
                };
            }
        }
        if (cleanup.succeeded &&
            (!operations.hide_native() || operations.is_native_visible()) &&
            (!operations.hide_native() || operations.is_native_visible())) {
            cleanup = {.error = WindowRevealCloakError::NativeHideFailed};
        }
        if (cleanup.succeeded && !operations.flush_compositor()) {
            cleanup = {.error = WindowRevealCloakError::CleanupFlushFailed};
        }
        if (cleanup.succeeded) {
            state.owns_app_cloak = true;
            state.prepared = true;
            state.exposure_armed = false;
        }
        return WindowRevealCloakResult{
            .error = error,
            .cleanup_attempted = true,
            .cleanup_succeeded = cleanup.succeeded,
            .cleanup_error = cleanup.error,
        };
    };

    if (!operations.flush_compositor()) {
        return fail_hidden(WindowRevealCloakError::CompositorFlushFailed);
    }
    const std::optional<uint32_t> reasons = operations.read_cloak_reasons();
    if (!reasons || *reasons != 0 || !operations.is_native_visible()) {
        return fail_hidden(WindowRevealCloakError::RevealVerificationFailed);
    }

    state = {};
    return {.succeeded = true};
}

}  // namespace leisure::detail
