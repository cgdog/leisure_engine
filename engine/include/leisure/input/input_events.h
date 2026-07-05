#pragma once

#include "leisure/input/input_types.h"

#include <string>

#include <leisure/math/math.h>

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
    Vec2 position = Vec2(0.0f);
};

struct MouseScrollEvent {
    Vec2 offset = Vec2(0.0f);
};

struct TextInputEvent {
    std::string utf8;
};

enum class TextCompositionEventType {
    Update,
    Commit,
    Cancel,
};

struct TextCompositionEvent {
    TextCompositionEventType type = TextCompositionEventType::Update;
    std::string utf8;
};

}  // namespace leisure
