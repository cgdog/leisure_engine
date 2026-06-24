#pragma once

#include "leisure/input/input_types.h"

#include <cstdint>
#include <string_view>

#include <glm/glm.hpp>

namespace leisure {

using InputDeviceId = uint32_t;

enum class InputDeviceType {
    Keyboard,
    Mouse,
};

class IInputDevice {
public:
    virtual ~IInputDevice() = default;

    virtual InputDeviceId GetId() const = 0;
    virtual InputDeviceType GetType() const = 0;
    virtual std::string_view GetName() const = 0;
    virtual bool IsConnected() const = 0;
    virtual bool IsEnabled() const = 0;
};

class IKeyboardDevice : public IInputDevice {
public:
    virtual bool IsKeyDown(KeyCode key) const = 0;
    virtual bool WasKeyPressedThisFrame(KeyCode key) const = 0;
    virtual bool WasKeyReleasedThisFrame(KeyCode key) const = 0;
};

class IMouseDevice : public IInputDevice {
public:
    virtual bool IsButtonDown(MouseButton button) const = 0;
    virtual bool WasButtonPressedThisFrame(MouseButton button) const = 0;
    virtual bool WasButtonReleasedThisFrame(MouseButton button) const = 0;
    virtual glm::vec2 GetPosition() const = 0;
    virtual glm::vec2 GetDelta() const = 0;
    virtual glm::vec2 GetScrollDelta() const = 0;
};

}  // namespace leisure
