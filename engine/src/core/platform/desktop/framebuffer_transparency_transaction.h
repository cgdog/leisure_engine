#pragma once

#include <utility>

namespace leisure::detail {

// Commits the logical framebuffer-transparency state only after the native
// compositor policy has accepted the same value.  The native operation is
// injectable so failure and retry behavior stay unit-testable without a HWND.
template <typename NativeApplier>
bool ApplyFramebufferTransparencyTransaction(
    bool requested, bool& committed, NativeApplier&& apply_native) {
    if (!std::forward<NativeApplier>(apply_native)(requested)) return false;
    committed = requested;
    return true;
}

template <typename NativeApplier>
bool ReassertFramebufferTransparencyPolicy(
    bool committed, NativeApplier&& apply_native) {
    return std::forward<NativeApplier>(apply_native)(committed);
}

}  // namespace leisure::detail
