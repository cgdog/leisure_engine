#pragma once

#include <leisure/core/window.h>

namespace leisure::detail {

struct WindowRevealStartupState {
  bool create_visible = true;
  bool reveal_pending = false;
  bool defer_window_mode = false;
  bool defer_desktop_integration = false;
  bool defer_tray_icon = false;
};

constexpr WindowRevealStartupState ResolveWindowRevealStartup(
    bool initially_visible, bool reveal_after_first_present,
    bool host_owns_window, bool defer_windows_shell_integrations) {
  const bool defer_reveal =
      reveal_after_first_present && !host_owns_window;
  return {
      .create_visible = initially_visible && !defer_reveal,
      .reveal_pending = defer_reveal,
      .defer_window_mode = defer_reveal,
      .defer_desktop_integration =
          defer_reveal && defer_windows_shell_integrations,
      .defer_tray_icon = defer_reveal && defer_windows_shell_integrations,
  };
}

enum class WindowRevealPresentAction {
  None,
  KeepHidden,
  Reveal,
};

enum class ExternalCoverPresentAction {
  KeepHidden,
  RestageHidden,
  ArmForNextFrame,
  Handoff,
};

enum class ExternalCoverArmSchedulingAction {
  WaitForFreshVisibleFrame,
  RetryAfterNextWarmupPresent,
  Shutdown,
};

constexpr ExternalCoverArmSchedulingAction
ResolveExternalCoverArmSchedulingAction(
    FirstPresentRevealArmResult result) {
  switch (result) {
    case FirstPresentRevealArmResult::Succeeded:
      return ExternalCoverArmSchedulingAction::WaitForFreshVisibleFrame;
    case FirstPresentRevealArmResult::RetryableFailure:
      return ExternalCoverArmSchedulingAction::RetryAfterNextWarmupPresent;
    case FirstPresentRevealArmResult::FatalFailure:
      return ExternalCoverArmSchedulingAction::Shutdown;
  }
  return ExternalCoverArmSchedulingAction::Shutdown;
}

constexpr bool ResolveExternalCoverStaging(
    bool reveal_pending, bool external_cover_requested) {
  return reveal_pending && external_cover_requested;
}

constexpr bool ResolveExternalCoverVisibleFrameReady(
    bool visible_frame_pending, bool rendered_after_arm) {
  return visible_frame_pending && rendered_after_arm;
}

constexpr ExternalCoverPresentAction ResolveExternalCoverAfterPresent(
    bool visible_frame_pending, bool present_succeeded) {
  if (!present_succeeded) {
    return visible_frame_pending
               ? ExternalCoverPresentAction::RestageHidden
               : ExternalCoverPresentAction::KeepHidden;
  }
  return visible_frame_pending
             ? ExternalCoverPresentAction::Handoff
             : ExternalCoverPresentAction::ArmForNextFrame;
}

constexpr WindowRevealPresentAction ResolveWindowRevealAfterPresent(
    bool reveal_pending, bool present_succeeded,
    bool shutdown_requested = false) {
  if (!reveal_pending) return WindowRevealPresentAction::None;
  if (shutdown_requested) return WindowRevealPresentAction::KeepHidden;
  return present_succeeded ? WindowRevealPresentAction::Reveal
                           : WindowRevealPresentAction::KeepHidden;
}

constexpr bool ResolveWindowRevealPendingAfterAttempt(
    bool reveal_pending, bool reveal_attempted, bool reveal_succeeded) {
  return reveal_pending && !(reveal_attempted && reveal_succeeded);
}

}  // namespace leisure::detail
