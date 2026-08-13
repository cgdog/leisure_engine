#pragma once

#include <optional>

namespace leisure::detail {

template <typename NativeStateReader, typename StateApplier>
bool ApplyMousePassthroughWithNativeVerification(
    bool requested, NativeStateReader&& read_native_state,
    StateApplier&& apply_state) {
  const std::optional<bool> previous = read_native_state();
  if (!previous) return false;

  apply_state(requested);
  const std::optional<bool> applied = read_native_state();
  if (applied && *applied == requested) return true;

  apply_state(*previous);
  return false;
}

}  // namespace leisure::detail
