#pragma once

#include "leisure/input/input_device.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/math/math.h>

namespace leisure {

enum class InputActionValueType {
    Button,
    Axis1D,
    Axis2D,
};

enum class InputActionPhase {
    Waiting,
    Started,
    Performed,
    Canceled,
};

struct InputValue {
    Vec2 value = Vec2(0.0f);

    float AsFloat() const { return value.x; }
    const Vec2& AsVector2() const { return value; }
    bool IsActuated(float threshold = 0.0001f) const;
};

enum class InputBindingType {
    Key,
    MouseButton,
    MousePosition,
    MouseDelta,
    MouseScroll,
    KeyboardVector2,
};

struct InputBinding {
    InputBindingType type = InputBindingType::Key;
    KeyCode key = KeyCode::Unknown;
    MouseButton mouse_button = MouseButton::Left;
    KeyCode up = KeyCode::Unknown;
    KeyCode down = KeyCode::Unknown;
    KeyCode left = KeyCode::Unknown;
    KeyCode right = KeyCode::Unknown;
    float scale = 1.0f;

    static InputBinding CreateKey(KeyCode key, float scale = 1.0f);
    static InputBinding CreateMouseButton(MouseButton button);
    static InputBinding CreateMousePosition();
    static InputBinding CreateMouseDelta(float scale = 1.0f);
    static InputBinding CreateMouseScroll(float scale = 1.0f);
    static InputBinding CreateKeyboardVector2(
        KeyCode up, KeyCode down, KeyCode left, KeyCode right,
        float scale = 1.0f);
};

class InputAction;

struct InputActionContext {
    const InputAction* action = nullptr;
    InputActionPhase phase = InputActionPhase::Waiting;
    InputValue value;
};

class InputAction {
public:
    using Callback = std::function<void(const InputActionContext&)>;

    InputAction(std::string name, InputActionValueType value_type);

    const std::string& GetName() const { return name_; }
    InputActionValueType GetValueType() const { return value_type_; }
    InputActionPhase GetPhase() const { return phase_; }

    InputAction& AddBinding(const InputBinding& binding);
    InputAction& ClearBindings();
    InputAction& SetBindings(std::vector<InputBinding> bindings);
    const std::vector<InputBinding>& GetBindings() const { return bindings_; }

    const InputValue& ReadValue() const { return value_; }
    bool IsPressed() const { return value_.IsActuated(); }
    bool WasPressedThisFrame() const { return pressed_this_frame_; }
    bool WasReleasedThisFrame() const { return released_this_frame_; }

    uint64_t AddCallback(Callback callback);
    void RemoveCallback(uint64_t callback_id);

private:
    friend class InputActionMap;

    void BeginFrame();
    void CancelAndReset();
    void Evaluate(const IKeyboardDevice* keyboard, const IMouseDevice* mouse);
    InputValue ReadBinding(const InputBinding& binding,
                           const IKeyboardDevice* keyboard,
                           const IMouseDevice* mouse) const;
    void Notify(InputActionPhase phase);

    std::string name_;
    InputActionValueType value_type_ = InputActionValueType::Button;
    InputActionPhase phase_ = InputActionPhase::Waiting;
    InputValue value_;
    InputValue previous_value_;
    bool pressed_this_frame_ = false;
    bool released_this_frame_ = false;
    uint64_t next_callback_id_ = 1;
    std::vector<InputBinding> bindings_;
    std::vector<std::pair<uint64_t, Callback>> callbacks_;
};

class InputActionMap {
public:
    explicit InputActionMap(std::string name);
    ~InputActionMap();

    InputActionMap(const InputActionMap&) = delete;
    InputActionMap& operator=(const InputActionMap&) = delete;

    const std::string& GetName() const { return name_; }
    InputAction& AddAction(std::string name, InputActionValueType value_type);
    InputAction* FindAction(std::string_view name);
    const InputAction* FindAction(std::string_view name) const;

    void Enable() { enabled_ = true; }
    void Disable();
    bool IsEnabled() const { return enabled_; }

private:
    friend class InputSystem;

    void BeginFrame();
    void Evaluate(const IKeyboardDevice* keyboard, const IMouseDevice* mouse);

    std::string name_;
    bool enabled_ = false;
    std::vector<std::unique_ptr<InputAction>> actions_;
};

}  // namespace leisure
