#pragma once

#include <cstdint>

namespace leisure {

/** Backend-independent physical keyboard key identifiers. */
enum class KeyCode : uint16_t {
    Unknown = 0,
    Space,
    Apostrophe,
    Comma,
    Minus,
    Period,
    Slash,
    Number0,
    Number1,
    Number2,
    Number3,
    Number4,
    Number5,
    Number6,
    Number7,
    Number8,
    Number9,
    Semicolon,
    Equal,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    LeftBracket,
    Backslash,
    RightBracket,
    GraveAccent,
    Escape,
    Enter,
    Tab,
    Backspace,
    Insert,
    Delete,
    Right,
    Left,
    Down,
    Up,
    PageUp,
    PageDown,
    Home,
    End,
    CapsLock,
    ScrollLock,
    NumLock,
    PrintScreen,
    Pause,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    LeftShift,
    LeftControl,
    LeftAlt,
    LeftSuper,
    RightShift,
    RightControl,
    RightAlt,
    RightSuper,
    Menu,
    Count,
};

/** Backend-independent mouse button identifiers. */
enum class MouseButton : uint8_t {
    Left = 0,
    Right,
    Middle,
    Button4,
    Button5,
    Button6,
    Button7,
    Button8,
    Count,
};

/** Edge or repeat state carried by button events. */
enum class InputButtonAction : uint8_t {
    Press,
    Release,
    Repeat,
};

/** Modifier flags reported alongside keyboard and mouse events. */
enum class InputModifier : uint32_t {
    None = 0,
    Shift = 1u << 0,
    Control = 1u << 1,
    Alt = 1u << 2,
    Super = 1u << 3,
    CapsLock = 1u << 4,
    NumLock = 1u << 5,
};

/** Bitwise combination of InputModifier values. */
using InputModifierMask = uint32_t;

/** Converts one InputModifier flag to its mask representation. */
constexpr InputModifierMask ToMask(InputModifier modifier) {
    return static_cast<InputModifierMask>(modifier);
}

}  // namespace leisure
