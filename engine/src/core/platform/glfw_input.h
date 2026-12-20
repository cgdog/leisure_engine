#pragma once

#include "leisure/input/input_types.h"

#include <GLFW/glfw3.h>
#include <cstdint>
#include <string>

namespace leisure::glfw_input {

inline std::string CodepointToUtf8(uint32_t codepoint) {
    std::string utf8;
    if (codepoint <= 0x7Fu) {
        utf8.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FFu) {
        utf8.push_back(static_cast<char>(
            0xC0u | ((codepoint >> 6u) & 0x1Fu)));
        utf8.push_back(static_cast<char>(
            0x80u | (codepoint & 0x3Fu)));
    } else if (codepoint >= 0xD800u && codepoint <= 0xDFFFu) {
        return {};
    } else if (codepoint <= 0xFFFFu) {
        utf8.push_back(static_cast<char>(
            0xE0u | ((codepoint >> 12u) & 0x0Fu)));
        utf8.push_back(static_cast<char>(
            0x80u | ((codepoint >> 6u) & 0x3Fu)));
        utf8.push_back(static_cast<char>(
            0x80u | (codepoint & 0x3Fu)));
    } else if (codepoint <= 0x10FFFFu) {
        utf8.push_back(static_cast<char>(
            0xF0u | ((codepoint >> 18u) & 0x07u)));
        utf8.push_back(static_cast<char>(
            0x80u | ((codepoint >> 12u) & 0x3Fu)));
        utf8.push_back(static_cast<char>(
            0x80u | ((codepoint >> 6u) & 0x3Fu)));
        utf8.push_back(static_cast<char>(
            0x80u | (codepoint & 0x3Fu)));
    }
    return utf8;
}

inline KeyCode ToKeyCode(int key) {
    switch (key) {
    case GLFW_KEY_SPACE:
        return KeyCode::Space;
    case GLFW_KEY_APOSTROPHE:
        return KeyCode::Apostrophe;
    case GLFW_KEY_COMMA:
        return KeyCode::Comma;
    case GLFW_KEY_MINUS:
        return KeyCode::Minus;
    case GLFW_KEY_PERIOD:
        return KeyCode::Period;
    case GLFW_KEY_SLASH:
        return KeyCode::Slash;
    case GLFW_KEY_0:
        return KeyCode::Number0;
    case GLFW_KEY_1:
        return KeyCode::Number1;
    case GLFW_KEY_2:
        return KeyCode::Number2;
    case GLFW_KEY_3:
        return KeyCode::Number3;
    case GLFW_KEY_4:
        return KeyCode::Number4;
    case GLFW_KEY_5:
        return KeyCode::Number5;
    case GLFW_KEY_6:
        return KeyCode::Number6;
    case GLFW_KEY_7:
        return KeyCode::Number7;
    case GLFW_KEY_8:
        return KeyCode::Number8;
    case GLFW_KEY_9:
        return KeyCode::Number9;
    case GLFW_KEY_SEMICOLON:
        return KeyCode::Semicolon;
    case GLFW_KEY_EQUAL:
        return KeyCode::Equal;
    case GLFW_KEY_A:
        return KeyCode::A;
    case GLFW_KEY_B:
        return KeyCode::B;
    case GLFW_KEY_C:
        return KeyCode::C;
    case GLFW_KEY_D:
        return KeyCode::D;
    case GLFW_KEY_E:
        return KeyCode::E;
    case GLFW_KEY_F:
        return KeyCode::F;
    case GLFW_KEY_G:
        return KeyCode::G;
    case GLFW_KEY_H:
        return KeyCode::H;
    case GLFW_KEY_I:
        return KeyCode::I;
    case GLFW_KEY_J:
        return KeyCode::J;
    case GLFW_KEY_K:
        return KeyCode::K;
    case GLFW_KEY_L:
        return KeyCode::L;
    case GLFW_KEY_M:
        return KeyCode::M;
    case GLFW_KEY_N:
        return KeyCode::N;
    case GLFW_KEY_O:
        return KeyCode::O;
    case GLFW_KEY_P:
        return KeyCode::P;
    case GLFW_KEY_Q:
        return KeyCode::Q;
    case GLFW_KEY_R:
        return KeyCode::R;
    case GLFW_KEY_S:
        return KeyCode::S;
    case GLFW_KEY_T:
        return KeyCode::T;
    case GLFW_KEY_U:
        return KeyCode::U;
    case GLFW_KEY_V:
        return KeyCode::V;
    case GLFW_KEY_W:
        return KeyCode::W;
    case GLFW_KEY_X:
        return KeyCode::X;
    case GLFW_KEY_Y:
        return KeyCode::Y;
    case GLFW_KEY_Z:
        return KeyCode::Z;
    case GLFW_KEY_LEFT_BRACKET:
        return KeyCode::LeftBracket;
    case GLFW_KEY_BACKSLASH:
        return KeyCode::Backslash;
    case GLFW_KEY_RIGHT_BRACKET:
        return KeyCode::RightBracket;
    case GLFW_KEY_GRAVE_ACCENT:
        return KeyCode::GraveAccent;
    case GLFW_KEY_ESCAPE:
        return KeyCode::Escape;
    case GLFW_KEY_ENTER:
        return KeyCode::Enter;
    case GLFW_KEY_TAB:
        return KeyCode::Tab;
    case GLFW_KEY_BACKSPACE:
        return KeyCode::Backspace;
    case GLFW_KEY_INSERT:
        return KeyCode::Insert;
    case GLFW_KEY_DELETE:
        return KeyCode::Delete;
    case GLFW_KEY_RIGHT:
        return KeyCode::Right;
    case GLFW_KEY_LEFT:
        return KeyCode::Left;
    case GLFW_KEY_DOWN:
        return KeyCode::Down;
    case GLFW_KEY_UP:
        return KeyCode::Up;
    case GLFW_KEY_PAGE_UP:
        return KeyCode::PageUp;
    case GLFW_KEY_PAGE_DOWN:
        return KeyCode::PageDown;
    case GLFW_KEY_HOME:
        return KeyCode::Home;
    case GLFW_KEY_END:
        return KeyCode::End;
    case GLFW_KEY_CAPS_LOCK:
        return KeyCode::CapsLock;
    case GLFW_KEY_SCROLL_LOCK:
        return KeyCode::ScrollLock;
    case GLFW_KEY_NUM_LOCK:
        return KeyCode::NumLock;
    case GLFW_KEY_PRINT_SCREEN:
        return KeyCode::PrintScreen;
    case GLFW_KEY_PAUSE:
        return KeyCode::Pause;
    case GLFW_KEY_F1:
        return KeyCode::F1;
    case GLFW_KEY_F2:
        return KeyCode::F2;
    case GLFW_KEY_F3:
        return KeyCode::F3;
    case GLFW_KEY_F4:
        return KeyCode::F4;
    case GLFW_KEY_F5:
        return KeyCode::F5;
    case GLFW_KEY_F6:
        return KeyCode::F6;
    case GLFW_KEY_F7:
        return KeyCode::F7;
    case GLFW_KEY_F8:
        return KeyCode::F8;
    case GLFW_KEY_F9:
        return KeyCode::F9;
    case GLFW_KEY_F10:
        return KeyCode::F10;
    case GLFW_KEY_F11:
        return KeyCode::F11;
    case GLFW_KEY_F12:
        return KeyCode::F12;
    case GLFW_KEY_LEFT_SHIFT:
        return KeyCode::LeftShift;
    case GLFW_KEY_LEFT_CONTROL:
        return KeyCode::LeftControl;
    case GLFW_KEY_LEFT_ALT:
        return KeyCode::LeftAlt;
    case GLFW_KEY_LEFT_SUPER:
        return KeyCode::LeftSuper;
    case GLFW_KEY_RIGHT_SHIFT:
        return KeyCode::RightShift;
    case GLFW_KEY_RIGHT_CONTROL:
        return KeyCode::RightControl;
    case GLFW_KEY_RIGHT_ALT:
        return KeyCode::RightAlt;
    case GLFW_KEY_RIGHT_SUPER:
        return KeyCode::RightSuper;
    case GLFW_KEY_MENU:
        return KeyCode::Menu;
    default:
        return KeyCode::Unknown;
    }
}

inline MouseButton ToMouseButton(int button) {
    switch (button) {
    case GLFW_MOUSE_BUTTON_LEFT:
        return MouseButton::Left;
    case GLFW_MOUSE_BUTTON_RIGHT:
        return MouseButton::Right;
    case GLFW_MOUSE_BUTTON_MIDDLE:
        return MouseButton::Middle;
    case GLFW_MOUSE_BUTTON_4:
        return MouseButton::Button4;
    case GLFW_MOUSE_BUTTON_5:
        return MouseButton::Button5;
    case GLFW_MOUSE_BUTTON_6:
        return MouseButton::Button6;
    case GLFW_MOUSE_BUTTON_7:
        return MouseButton::Button7;
    case GLFW_MOUSE_BUTTON_8:
        return MouseButton::Button8;
    default:
        return MouseButton::Count;
    }
}

inline InputButtonAction ToButtonAction(int action) {
    switch (action) {
    case GLFW_PRESS:
        return InputButtonAction::Press;
    case GLFW_REPEAT:
        return InputButtonAction::Repeat;
    default:
        return InputButtonAction::Release;
    }
}

inline InputModifierMask ToModifierMask(int modifiers) {
    InputModifierMask result = 0;
    if ((modifiers & GLFW_MOD_SHIFT) != 0) {
        result |= ToMask(InputModifier::Shift);
    }
    if ((modifiers & GLFW_MOD_CONTROL) != 0) {
        result |= ToMask(InputModifier::Control);
    }
    if ((modifiers & GLFW_MOD_ALT) != 0) {
        result |= ToMask(InputModifier::Alt);
    }
    if ((modifiers & GLFW_MOD_SUPER) != 0) {
        result |= ToMask(InputModifier::Super);
    }

#if defined(GLFW_MOD_CAPS_LOCK)
    if ((modifiers & GLFW_MOD_CAPS_LOCK) != 0) {
        result |= ToMask(InputModifier::CapsLock);
    }
#endif
#if defined(GLFW_MOD_NUM_LOCK)
    if ((modifiers & GLFW_MOD_NUM_LOCK) != 0) {
        result |= ToMask(InputModifier::NumLock);
    }
#endif
    return result;
}

}  // namespace leisure::glfw_input
