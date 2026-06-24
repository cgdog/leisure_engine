#pragma once

#include "leisure/input/input_types.h"

#include <glm/glm.hpp>

namespace leisure {

struct KeyEvent {
    KeyCode key = KeyCode::Unknown;
    InputButtonAction action = InputButtonAction::Release;
    InputModifierMask modifiers = 0;
};

struct MouseButtonEvent {
    MouseButton button = MouseButton::Left;
    InputButtonAction action = InputButtonAction::Release;
    InputModifierMask modifiers = 0;
};

struct MouseMoveEvent {
    glm::vec2 position = glm::vec2(0.0f);
};

struct MouseScrollEvent {
    glm::vec2 offset = glm::vec2(0.0f);
};

}  // namespace leisure
