#pragma once

namespace leisure::detail {

struct WindowRevealExternalCoverState {
  bool prepared = false;
  bool visible_under_cover = false;
};

enum class WindowRevealExternalCoverError {
  None,
  InvalidState,
  NativeShowFailed,
  NativeMaterializeFailed,
  NativeHideFailed,
  CompositorFlushFailed,
  VisibilityVerificationFailed,
  RollbackCompositorFlushFailed,
  RollbackVisibilityVerificationFailed,
};

constexpr const char* WindowRevealExternalCoverErrorName(
    WindowRevealExternalCoverError error) {
  switch (error) {
    case WindowRevealExternalCoverError::None:
      return "none";
    case WindowRevealExternalCoverError::InvalidState:
      return "invalid state";
    case WindowRevealExternalCoverError::NativeShowFailed:
      return "native show failed";
    case WindowRevealExternalCoverError::NativeMaterializeFailed:
      return "native materialize failed";
    case WindowRevealExternalCoverError::NativeHideFailed:
      return "native hide failed";
    case WindowRevealExternalCoverError::CompositorFlushFailed:
      return "compositor flush failed";
    case WindowRevealExternalCoverError::VisibilityVerificationFailed:
      return "visibility verification failed";
    case WindowRevealExternalCoverError::RollbackCompositorFlushFailed:
      return "rollback compositor flush failed";
    case WindowRevealExternalCoverError::RollbackVisibilityVerificationFailed:
      return "rollback visibility verification failed";
  }
  return "unknown";
}

struct WindowRevealExternalCoverResult {
  bool succeeded = false;
  WindowRevealExternalCoverError error =
      WindowRevealExternalCoverError::None;
};

constexpr bool IsWindowRevealExternalCoverArmRetryable(
    const WindowRevealExternalCoverResult& result) {
  return !result.succeeded &&
      (result.error == WindowRevealExternalCoverError::NativeShowFailed ||
       result.error ==
           WindowRevealExternalCoverError::NativeMaterializeFailed ||
       result.error ==
           WindowRevealExternalCoverError::CompositorFlushFailed ||
       result.error ==
           WindowRevealExternalCoverError::VisibilityVerificationFailed);
}

template <typename ShowNativeWithoutActivation, typename MaterializeNative,
          typename HideNative, typename IsNativeVisible,
          typename FlushCompositor>
struct WindowRevealExternalCoverOperations {
  ShowNativeWithoutActivation show_native_without_activation;
  MaterializeNative materialize_native;
  HideNative hide_native;
  IsNativeVisible is_native_visible;
  FlushCompositor flush_compositor;
};

template <typename Operations>
WindowRevealExternalCoverResult PrepareExternalCoverReveal(
    WindowRevealExternalCoverState& state, Operations& operations) {
  if (state.prepared || state.visible_under_cover ||
      operations.is_native_visible()) {
    return {.error = WindowRevealExternalCoverError::InvalidState};
  }
  state.prepared = true;
  return {.succeeded = true};
}

template <typename Operations>
WindowRevealExternalCoverResult ArmExternalCoverReveal(
    WindowRevealExternalCoverState& state, Operations& operations) {
  if (!state.prepared || state.visible_under_cover ||
      operations.is_native_visible()) {
    return {.error = WindowRevealExternalCoverError::InvalidState};
  }
  const auto rollback_hidden = [&](WindowRevealExternalCoverError error) {
    operations.hide_native();
    if (operations.is_native_visible()) {
      return WindowRevealExternalCoverResult{
          .error = WindowRevealExternalCoverError::
              RollbackVisibilityVerificationFailed};
    }
    if (!operations.flush_compositor()) {
      return WindowRevealExternalCoverResult{
          .error = WindowRevealExternalCoverError::
              RollbackCompositorFlushFailed};
    }
    if (operations.is_native_visible()) {
      return WindowRevealExternalCoverResult{
          .error = WindowRevealExternalCoverError::
              RollbackVisibilityVerificationFailed};
    }
    return WindowRevealExternalCoverResult{.error = error};
  };
  if (!operations.show_native_without_activation()) {
    return rollback_hidden(WindowRevealExternalCoverError::NativeShowFailed);
  }
  if (!operations.materialize_native()) {
    return rollback_hidden(
        WindowRevealExternalCoverError::NativeMaterializeFailed);
  }
  if (!operations.flush_compositor()) {
    return rollback_hidden(
        WindowRevealExternalCoverError::CompositorFlushFailed);
  }
  if (!operations.is_native_visible()) {
    return rollback_hidden(
        WindowRevealExternalCoverError::VisibilityVerificationFailed);
  }
  state.visible_under_cover = true;
  return {.succeeded = true};
}

template <typename Operations>
WindowRevealExternalCoverResult CommitExternalCoverReveal(
    WindowRevealExternalCoverState& state, Operations& operations) {
  if (!state.prepared || !state.visible_under_cover ||
      !operations.is_native_visible()) {
    return {.error = WindowRevealExternalCoverError::InvalidState};
  }
  if (!operations.flush_compositor()) {
    return {.error = WindowRevealExternalCoverError::CompositorFlushFailed};
  }
  if (!operations.is_native_visible()) {
    return {
        .error =
            WindowRevealExternalCoverError::VisibilityVerificationFailed,
    };
  }
  state = {};
  return {.succeeded = true};
}

template <typename Operations>
WindowRevealExternalCoverResult CancelExternalCoverReveal(
    WindowRevealExternalCoverState& state, Operations& operations) {
  const bool transaction_pending = state.prepared || state.visible_under_cover;
  if (operations.is_native_visible()) {
    operations.hide_native();
    if (operations.is_native_visible()) {
      return {.error = WindowRevealExternalCoverError::NativeHideFailed};
    }
  }
  if (transaction_pending) {
    if (!operations.flush_compositor()) {
      return {.error =
                  WindowRevealExternalCoverError::CompositorFlushFailed};
    }
    if (operations.is_native_visible()) {
      return {.error = WindowRevealExternalCoverError::
                  VisibilityVerificationFailed};
    }
  }
  state = {};
  return {.succeeded = true};
}

}  // namespace leisure::detail
