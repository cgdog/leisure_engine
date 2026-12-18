#pragma once

#include <leisure/input/input_system.h>
#include <leisure/ui/overlay_ui.h>

namespace leisure::detail {

// A snapshot bit per key cannot represent two taps or a focus change between
// submissions. Copy before dispatch so commands cannot invalidate the view.
inline void AppendOverlayKeyEvents(const InputSystem& input, UiInputFrame& frame) {
    for (const KeyEvent& edge : input.GetKeyTransitions()) {
        frame.key_events.push_back(UiKeyEvent{
            .type = edge.action == InputButtonAction::Press ?
                UiKeyEventType::Down : UiKeyEventType::Up,
            .key = edge.key,
            .modifiers = edge.modifiers,
        });
    }
}

}  // namespace leisure::detail
