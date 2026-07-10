#pragma once

#include "leisure/input/input_types.h"

#include <cstdint>
#include <string_view>

#include <leisure/math/math.h>

namespace leisure {

/** Stable identifier assigned to a registered input device. */
using InputDeviceId = uint32_t;

/** Physical device family exposed by IInputDevice. */
enum class InputDeviceType {
    Keyboard,
    Mouse,
};

/** Read-only common interface for physical input devices. */
class IInputDevice {
public:
    virtual ~IInputDevice() = default;

    /** Returns the stable device identifier. */
    virtual InputDeviceId GetId() const = 0;
    /** Returns the device family. */
    virtual InputDeviceType GetType() const = 0;
    /** Returns a human-readable device name. */
    virtual std::string_view GetName() const = 0;
    /** Returns whether the physical device is currently connected. */
    virtual bool IsConnected() const = 0;
    /** Returns whether the device contributes input state. */
    virtual bool IsEnabled() const = 0;
};

/** Read-only keyboard state and frame-edge queries. */
class IKeyboardDevice : public IInputDevice {
public:
    /** Returns whether a key is currently held. */
    virtual bool IsKeyDown(KeyCode key) const = 0;
    /** Returns whether a key transitioned to pressed this frame. */
    virtual bool WasKeyPressedThisFrame(KeyCode key) const = 0;
    /** Returns whether a key transitioned to released this frame. */
    virtual bool WasKeyReleasedThisFrame(KeyCode key) const = 0;
    /** Returns modifiers accompanying this frame's press edge. */
    virtual InputModifierMask GetPressedModifiersThisFrame(KeyCode key)
        const = 0;
    /** Returns modifiers accompanying this frame's release edge. */
    virtual InputModifierMask GetReleasedModifiersThisFrame(KeyCode key)
        const = 0;
};

/** Read-only mouse buttons, pointer position, delta, and scroll state. */
class IMouseDevice : public IInputDevice {
public:
    /** Returns whether a mouse button is currently held. */
    virtual bool IsButtonDown(MouseButton button) const = 0;
    /** Returns whether a button transitioned to pressed this frame. */
    virtual bool WasButtonPressedThisFrame(MouseButton button) const = 0;
    /** Returns whether a button transitioned to released this frame. */
    virtual bool WasButtonReleasedThisFrame(MouseButton button) const = 0;
    /** Returns current absolute pointer position. */
    virtual Vec2 GetPosition() const = 0;
    /** Returns pointer movement accumulated this frame. */
    virtual Vec2 GetDelta() const = 0;
    /** Returns scroll movement accumulated this frame. */
    virtual Vec2 GetScrollDelta() const = 0;
};

}  // namespace leisure
