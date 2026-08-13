#pragma once

#include <leisure/core/engine.h>

namespace leisure::detail {

// A Win32 DirectComposition target inherits its transparent composition
// contract from the HWND's creation-time non-client shape. Create an
// alpha-capable D3D12 window undecorated, bind the composition swapchain, then
// restore the requested decoration while the owned window is still hidden.
constexpr bool ShouldDeferInitialWindowDecorationForAlphaComposition(
    bool windows_d3d12, bool transparency_capable, bool decorated) {
  return windows_d3d12 && transparency_capable && decorated;
}

enum class SwapchainReconfigureFailureDisposition {
  PreviousStateRestored,
  FatalSwapchainLoss,
};

constexpr SwapchainReconfigureFailureDisposition
ClassifySwapchainReconfigureFailure(bool swapchain_remains_valid) {
  return swapchain_remains_valid
      ? SwapchainReconfigureFailureDisposition::PreviousStateRestored
      : SwapchainReconfigureFailureDisposition::FatalSwapchainLoss;
}

struct TransparentPresentationRequestDecision {
  TransparentPresentationState state;
  TransparentPresentationRequestResult result =
      TransparentPresentationRequestResult::Unavailable;
};

constexpr TransparentPresentationRequestDecision
QueueTransparentPresentation(TransparentPresentationState state,
                             bool enabled) {
  if (enabled && !state.capable) {
    ++state.requested_generation;
    state.completed_generation = state.requested_generation;
    state.desired = state.committed;
    state.transition = TransparentPresentationTransitionResult::Failed;
    return {state, TransparentPresentationRequestResult::Unavailable};
  }

  if (state.desired == enabled) {
    return {
        state,
        state.transition == TransparentPresentationTransitionResult::Pending
            ? TransparentPresentationRequestResult::Queued
            : TransparentPresentationRequestResult::AlreadyCommitted,
    };
  }

  ++state.requested_generation;
  state.desired = enabled;
  if (state.desired == state.committed) {
    state.completed_generation = state.requested_generation;
    state.transition = TransparentPresentationTransitionResult::Succeeded;
    return {state, TransparentPresentationRequestResult::AlreadyCommitted};
  }
  state.transition = TransparentPresentationTransitionResult::Pending;
  return {state, TransparentPresentationRequestResult::Queued};
}

constexpr TransparentPresentationState ResolveTransparentPresentation(
    TransparentPresentationState state, uint64_t generation, bool succeeded) {
  if (state.transition !=
          TransparentPresentationTransitionResult::Pending ||
      generation != state.requested_generation) {
    return state;
  }
  if (succeeded) {
    state.committed = state.desired;
    state.transition = TransparentPresentationTransitionResult::Succeeded;
  } else {
    state.desired = state.committed;
    state.transition = TransparentPresentationTransitionResult::Failed;
  }
  state.completed_generation = generation;
  return state;
}

}  // namespace leisure::detail
