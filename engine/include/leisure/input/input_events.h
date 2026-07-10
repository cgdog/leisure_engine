#pragma once

#include "leisure/input/input_types.h"

#include <string>

#include <leisure/math/math.h>

namespace leisure {

/** Keyboard press, release, or repeat event. */
struct KeyEvent {
    /** Key whose state changed. */
    KeyCode key = KeyCode::Unknown;
    /** New edge/repeat state. */
    InputButtonAction action = InputButtonAction::Release;
    /** Modifier mask reported with the event. */
    InputModifierMask modifiers = 0;
};

/** Mouse-button press or release event. */
struct MouseButtonEvent {
    /** Button whose state changed. */
    MouseButton button = MouseButton::Left;
    /** New edge state. */
    InputButtonAction action = InputButtonAction::Release;
    /** Modifier mask reported with the event. */
    InputModifierMask modifiers = 0;
};

/** Absolute pointer-position event in window content coordinates. */
struct MouseMoveEvent {
    /** Latest pointer position. */
    Vec2 position = Vec2(0.0f);
};

/** Two-dimensional mouse wheel or trackpad scroll event. */
struct MouseScrollEvent {
    /** Horizontal and vertical scroll offsets. */
    Vec2 offset = Vec2(0.0f);
};

/** Committed UTF-8 text input suitable for text widgets. */
struct TextInputEvent {
    /** One or more committed UTF-8 code points. */
    std::string utf8;
};

/** Stage of an input-method-editor composition. */
enum class TextCompositionEventType {
    Update,
    Commit,
    Cancel,
};

/** UTF-8 input-method-editor composition update. */
struct TextCompositionEvent {
    /** Composition lifecycle stage. */
    TextCompositionEventType type = TextCompositionEventType::Update;
    /** Current or committed composition text. */
    std::string utf8;
};

}  // namespace leisure
