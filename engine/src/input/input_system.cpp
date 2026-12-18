#include "leisure/input/input_system.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace leisure {
namespace {

template <typename Enum>
constexpr size_t EnumIndex(Enum value) {
    return static_cast<size_t>(value);
}

class KeyboardDevice final : public IKeyboardDevice {
public:
    InputDeviceId GetId() const override { return 1; }
    InputDeviceType GetType() const override {
        return InputDeviceType::Keyboard;
    }
    std::string_view GetName() const override { return "Keyboard"; }
    bool IsConnected() const override { return true; }
    bool IsEnabled() const override { return true; }

    bool IsKeyDown(KeyCode key) const override {
        return Read(down_, key);
    }
    bool WasKeyPressedThisFrame(KeyCode key) const override {
        return Read(pressed_, key);
    }
    bool WasKeyReleasedThisFrame(KeyCode key) const override {
        return Read(released_, key);
    }
    InputModifierMask GetPressedModifiersThisFrame(KeyCode key)
        const override {
        return ReadModifier(pressed_modifiers_, key);
    }
    InputModifierMask GetReleasedModifiersThisFrame(KeyCode key)
        const override {
        return ReadModifier(released_modifiers_, key);
    }

    void BeginFrame() {
        pressed_.fill(false);
        released_.fill(false);
        pressed_modifiers_.fill(0);
        released_modifiers_.fill(0);
    }

    void ClearState() {
        down_.fill(false);
        pressed_.fill(false);
        released_.fill(false);
        pressed_modifiers_.fill(0);
        released_modifiers_.fill(0);
    }

    bool Process(const KeyEvent& event) {
        const size_t index = EnumIndex(event.key);
        if (event.key == KeyCode::Unknown || index >= down_.size()) {
            return false;
        }
        if (event.action == InputButtonAction::Press && !down_[index]) {
            down_[index] = pressed_[index] = true;
            pressed_modifiers_[index] = event.modifiers;
            return true;
        }
        if (event.action == InputButtonAction::Release && down_[index]) {
            down_[index] = false;
            released_[index] = true;
            released_modifiers_[index] = event.modifiers;
            return true;
        }
        return false;
    }

private:
    static bool Read(
        const std::array<bool, EnumIndex(KeyCode::Count)>& values,
        KeyCode key) {
        const size_t index = EnumIndex(key);
        return index < values.size() && values[index];
    }
    static InputModifierMask ReadModifier(
        const std::array<InputModifierMask, EnumIndex(KeyCode::Count)>& values,
        KeyCode key) {
        const size_t index = EnumIndex(key);
        return index < values.size() ? values[index] : 0;
    }

    std::array<bool, EnumIndex(KeyCode::Count)> down_{};
    std::array<bool, EnumIndex(KeyCode::Count)> pressed_{};
    std::array<bool, EnumIndex(KeyCode::Count)> released_{};
    std::array<InputModifierMask, EnumIndex(KeyCode::Count)>
        pressed_modifiers_{};
    std::array<InputModifierMask, EnumIndex(KeyCode::Count)>
        released_modifiers_{};
};

class MouseDevice final : public IMouseDevice {
public:
    InputDeviceId GetId() const override { return 2; }
    InputDeviceType GetType() const override { return InputDeviceType::Mouse; }
    std::string_view GetName() const override { return "Mouse"; }
    bool IsConnected() const override { return true; }
    bool IsEnabled() const override { return true; }

    bool IsButtonDown(MouseButton button) const override {
        return Read(down_, button);
    }
    bool WasButtonPressedThisFrame(MouseButton button) const override {
        return Read(pressed_, button);
    }
    bool WasButtonReleasedThisFrame(MouseButton button) const override {
        return Read(released_, button);
    }
    Vec2 GetPosition() const override { return position_; }
    Vec2 GetDelta() const override { return delta_; }
    Vec2 GetScrollDelta() const override { return scroll_delta_; }

    void BeginFrame() {
        pressed_.fill(false);
        released_.fill(false);
        delta_ = Vec2(0.0f);
        scroll_delta_ = Vec2(0.0f);
    }

    void ClearState() {
        down_.fill(false);
        pressed_.fill(false);
        released_.fill(false);
        delta_ = Vec2(0.0f);
        scroll_delta_ = Vec2(0.0f);
    }

    void Process(const MouseButtonEvent& event) {
        if (event.button == MouseButton::Count) {
            return;
        }
        const size_t index = EnumIndex(event.button);
        if (event.action == InputButtonAction::Press) {
            pressed_[index] = !down_[index];
            down_[index] = true;
        } else if (event.action == InputButtonAction::Release) {
            released_[index] = down_[index];
            down_[index] = false;
        }
    }

    void Process(const MouseMoveEvent& event) {
        if (has_position_) {
            delta_ += event.position - position_;
        }
        position_ = event.position;
        has_position_ = true;
    }

    void SetPositionSilently(const Vec2& position) {
        position_ = position;
        has_position_ = true;
    }

    void Process(const MouseScrollEvent& event) {
        scroll_delta_ += event.offset;
    }

private:
    static bool Read(
        const std::array<bool, EnumIndex(MouseButton::Count)>& values,
        MouseButton button) {
        const size_t index = EnumIndex(button);
        return index < values.size() && values[index];
    }

    std::array<bool, EnumIndex(MouseButton::Count)> down_{};
    std::array<bool, EnumIndex(MouseButton::Count)> pressed_{};
    std::array<bool, EnumIndex(MouseButton::Count)> released_{};
    Vec2 position_ = Vec2(0.0f);
    Vec2 delta_ = Vec2(0.0f);
    Vec2 scroll_delta_ = Vec2(0.0f);
    bool has_position_ = false;
};

}  // namespace

bool InputValue::IsActuated(float threshold) const {
    return std::abs(value.x) > threshold || std::abs(value.y) > threshold;
}

InputBinding InputBinding::CreateKey(KeyCode key, float scale) {
    InputBinding binding;
    binding.type = InputBindingType::Key;
    binding.key = key;
    binding.scale = scale;
    return binding;
}

InputBinding InputBinding::CreateMouseButton(MouseButton button) {
    InputBinding binding;
    binding.type = InputBindingType::MouseButton;
    binding.mouse_button = button;
    return binding;
}

InputBinding InputBinding::CreateMousePosition() {
    InputBinding binding;
    binding.type = InputBindingType::MousePosition;
    return binding;
}

InputBinding InputBinding::CreateMouseDelta(float scale) {
    InputBinding binding;
    binding.type = InputBindingType::MouseDelta;
    binding.scale = scale;
    return binding;
}

InputBinding InputBinding::CreateMouseScroll(float scale) {
    InputBinding binding;
    binding.type = InputBindingType::MouseScroll;
    binding.scale = scale;
    return binding;
}

InputBinding InputBinding::CreateKeyboardAxis1D(
    KeyCode negative, KeyCode positive, float scale) {
    InputBinding binding;
    binding.type = InputBindingType::KeyboardAxis1D;
    binding.down = negative;
    binding.up = positive;
    binding.scale = scale;
    return binding;
}

InputBinding InputBinding::CreateKeyboardVector2(
    KeyCode up, KeyCode down, KeyCode left, KeyCode right, float scale) {
    InputBinding binding;
    binding.type = InputBindingType::KeyboardVector2;
    binding.up = up;
    binding.down = down;
    binding.left = left;
    binding.right = right;
    binding.scale = scale;
    return binding;
}

InputAction::InputAction(std::string name, InputActionValueType value_type)
    : name_(std::move(name)), value_type_(value_type) {
}

InputAction& InputAction::AddBinding(const InputBinding& binding) {
    bindings_.push_back(binding);
    return *this;
}

InputAction& InputAction::ClearBindings() {
    CancelAndReset();
    bindings_.clear();
    return *this;
}

InputAction& InputAction::SetBindings(std::vector<InputBinding> bindings) {
    CancelAndReset();
    bindings_ = std::move(bindings);
    return *this;
}

uint64_t InputAction::AddCallback(Callback callback) {
    if (!callback) {
        return 0;
    }
    const uint64_t callback_id = next_callback_id_++;
    callbacks_.emplace_back(callback_id, std::move(callback));
    return callback_id;
}

void InputAction::RemoveCallback(uint64_t callback_id) {
    std::erase_if(callbacks_, [callback_id](const auto& callback) {
        return callback.first == callback_id;
    });
}

void InputAction::BeginFrame() {
    pressed_this_frame_ = false;
    released_this_frame_ = false;
    if (phase_ == InputActionPhase::Canceled) {
        phase_ = InputActionPhase::Waiting;
    }
}

void InputAction::CancelAndReset() {
    const bool was_actuated = value_.IsActuated();
    value_ = {};
    previous_value_ = {};
    pressed_this_frame_ = false;
    released_this_frame_ = was_actuated;
    if (was_actuated || phase_ == InputActionPhase::Started ||
        phase_ == InputActionPhase::Performed) {
        phase_ = InputActionPhase::Canceled;
        Notify(phase_);
    } else {
        phase_ = InputActionPhase::Waiting;
    }
}

void InputAction::Evaluate(const IKeyboardDevice* keyboard,
                           const IMouseDevice* mouse) {
    previous_value_ = value_;
    value_ = {};

    for (const InputBinding& binding : bindings_) {
        const InputValue binding_value = ReadBinding(binding, keyboard, mouse);
        if (value_type_ == InputActionValueType::Axis2D) {
            value_.value += binding_value.value;
        } else if (std::abs(binding_value.value.x) >
                   std::abs(value_.value.x)) {
            value_.value.x = binding_value.value.x;
        }
    }

    if (value_type_ == InputActionValueType::Axis2D) {
        const float length = Length(value_.value);
        if (length > 1.0f &&
            std::none_of(bindings_.begin(), bindings_.end(),
                         [](const InputBinding& binding) {
                             return binding.type == InputBindingType::MouseDelta ||
                                 binding.type == InputBindingType::MousePosition ||
                                 binding.type == InputBindingType::MouseScroll;
                         })) {
            value_.value /= length;
        }
    }

    const bool was_actuated = previous_value_.IsActuated();
    const bool is_actuated = value_.IsActuated();
    const bool changed =
        Dot(value_.value - previous_value_.value,
                 value_.value - previous_value_.value) > 0.0000001f;

    if (!was_actuated && is_actuated) {
        pressed_this_frame_ = true;
        phase_ = InputActionPhase::Started;
        Notify(phase_);
        phase_ = InputActionPhase::Performed;
        Notify(phase_);
    } else if (was_actuated && !is_actuated) {
        released_this_frame_ = true;
        phase_ = InputActionPhase::Canceled;
        Notify(phase_);
    } else if (is_actuated && changed) {
        phase_ = InputActionPhase::Performed;
        Notify(phase_);
    } else if (!is_actuated && phase_ != InputActionPhase::Canceled) {
        phase_ = InputActionPhase::Waiting;
    }
}

InputValue InputAction::ReadBinding(
    const InputBinding& binding, const IKeyboardDevice* keyboard,
    const IMouseDevice* mouse) const {
    InputValue result;
    switch (binding.type) {
        case InputBindingType::Key:
            if (keyboard && keyboard->IsKeyDown(binding.key)) {
                result.value.x = binding.scale;
            }
            break;
        case InputBindingType::MouseButton:
            if (mouse && mouse->IsButtonDown(binding.mouse_button)) {
                result.value.x = binding.scale;
            }
            break;
        case InputBindingType::MousePosition:
            if (mouse) {
                result.value = mouse->GetPosition() * binding.scale;
            }
            break;
        case InputBindingType::MouseDelta:
            if (mouse) {
                result.value = mouse->GetDelta() * binding.scale;
            }
            break;
        case InputBindingType::MouseScroll:
            if (mouse) {
                result.value = mouse->GetScrollDelta() * binding.scale;
            }
            break;
        case InputBindingType::KeyboardAxis1D:
            if (keyboard) {
                result.value.x =
                    ((keyboard->IsKeyDown(binding.up) ? 1.0f : 0.0f) -
                     (keyboard->IsKeyDown(binding.down) ? 1.0f : 0.0f)) *
                    binding.scale;
            }
            break;
        case InputBindingType::KeyboardVector2:
            if (keyboard) {
                result.value.x =
                    (keyboard->IsKeyDown(binding.right) ? 1.0f : 0.0f) -
                    (keyboard->IsKeyDown(binding.left) ? 1.0f : 0.0f);
                result.value.y =
                    (keyboard->IsKeyDown(binding.up) ? 1.0f : 0.0f) -
                    (keyboard->IsKeyDown(binding.down) ? 1.0f : 0.0f);
                result.value *= binding.scale;
            }
            break;
    }
    return result;
}

void InputAction::Notify(InputActionPhase phase) {
    const InputActionContext context{
        .action = this,
        .phase = phase,
        .value = value_,
    };
    const auto callbacks = callbacks_;
    for (const auto& [id, callback] : callbacks) {
        (void)id;
        callback(context);
    }
}

InputActionMap::InputActionMap(std::string name) : name_(std::move(name)) {}
InputActionMap::~InputActionMap() = default;

InputAction& InputActionMap::AddAction(
    std::string name, InputActionValueType value_type) {
    actions_.push_back(
        std::make_unique<InputAction>(std::move(name), value_type));
    return *actions_.back();
}

InputAction* InputActionMap::FindAction(std::string_view name) {
    const auto it = std::find_if(
        actions_.begin(), actions_.end(),
        [name](const auto& action) { return action->GetName() == name; });
    return it == actions_.end() ? nullptr : it->get();
}

const InputAction* InputActionMap::FindAction(std::string_view name) const {
    const auto it = std::find_if(
        actions_.begin(), actions_.end(),
        [name](const auto& action) { return action->GetName() == name; });
    return it == actions_.end() ? nullptr : it->get();
}

void InputActionMap::BeginFrame() {
    for (const auto& action : actions_) {
        action->BeginFrame();
    }
}

void InputActionMap::Disable() {
    if (!enabled_) {
        return;
    }
    enabled_ = false;
    for (const auto& action : actions_) {
        action->CancelAndReset();
    }
}

void InputActionMap::Evaluate(
    const IKeyboardDevice* keyboard, const IMouseDevice* mouse) {
    if (!enabled_) {
        return;
    }
    for (const auto& action : actions_) {
        action->Evaluate(keyboard, mouse);
    }
}

class InputSystem::Impl {
public:
    // UI and diagnostic consumers observe the complete platform stream. Only
    // the action-facing copies are reset when capture ownership changes.
    KeyboardDevice keyboard;
    MouseDevice mouse;
    KeyboardDevice action_keyboard;
    MouseDevice action_mouse;
    InputCaptureState capture_state;
    std::vector<KeyEvent> key_transitions;
    std::vector<std::string> text_input;
    std::vector<TextCompositionEvent> text_composition;
    std::vector<std::unique_ptr<InputActionMap>> action_maps;
};

InputSystem::InputSystem(const InputSystemConfig& config)
    : impl_(std::make_unique<Impl>()) {
    if (config.enable_default_actions) {
        ConfigureDefaultActions(config.default_actions);
    }
}
InputSystem::~InputSystem() = default;

void InputSystem::BeginFrame() {
    impl_->keyboard.BeginFrame();
    impl_->key_transitions.clear();
    impl_->mouse.BeginFrame();
    impl_->action_keyboard.BeginFrame();
    impl_->action_mouse.BeginFrame();
    impl_->text_input.clear();
    impl_->text_composition.clear();
    for (const auto& action_map : impl_->action_maps) {
        action_map->BeginFrame();
    }
}

void InputSystem::Update() {
    const IKeyboardDevice* keyboard =
        impl_->capture_state.keyboard ? nullptr : &impl_->action_keyboard;
    const IMouseDevice* mouse =
        impl_->capture_state.mouse ? nullptr : &impl_->action_mouse;
    for (const auto& action_map : impl_->action_maps) {
        action_map->Evaluate(keyboard, mouse);
    }
}

void InputSystem::ProcessEvent(const KeyEvent& event) {
    if (impl_->keyboard.Process(event)) {
        impl_->key_transitions.push_back(event);
    }
    impl_->action_keyboard.Process(event);
}

std::span<const KeyEvent> InputSystem::GetKeyTransitions() const {
    return impl_->key_transitions;
}

void InputSystem::ProcessEvent(const MouseButtonEvent& event) {
    impl_->mouse.Process(event);
    impl_->action_mouse.Process(event);
}

void InputSystem::ProcessEvent(const MouseMoveEvent& event) {
    impl_->mouse.Process(event);
    impl_->action_mouse.Process(event);
}

void InputSystem::ProcessEvent(const MouseScrollEvent& event) {
    impl_->mouse.Process(event);
    impl_->action_mouse.Process(event);
}

void InputSystem::ProcessEvent(const TextInputEvent& event) {
    if (!event.utf8.empty()) {
        impl_->text_input.push_back(event.utf8);
    }
}

void InputSystem::ProcessEvent(const TextCompositionEvent& event) {
    if (event.type == TextCompositionEventType::Update ||
        event.type == TextCompositionEventType::Commit ||
        event.type == TextCompositionEventType::Cancel) {
        impl_->text_composition.push_back(event);
    }
}

std::vector<std::string> InputSystem::ConsumeTextInput() {
    std::vector<std::string> result;
    result.swap(impl_->text_input);
    return result;
}

std::vector<TextCompositionEvent> InputSystem::ConsumeTextComposition() {
    std::vector<TextCompositionEvent> result;
    result.swap(impl_->text_composition);
    return result;
}

void InputSystem::SetCaptureState(InputCaptureState capture_state) {
    if (capture_state.keyboard != impl_->capture_state.keyboard) {
        impl_->action_keyboard.ClearState();
    }
    if (capture_state.mouse != impl_->capture_state.mouse) {
        impl_->action_mouse.ClearState();
    }
    impl_->capture_state = capture_state;
}

InputCaptureState InputSystem::GetCaptureState() const {
    return impl_->capture_state;
}

bool InputSystem::IsKeyboardCaptured() const {
    return impl_->capture_state.keyboard;
}

bool InputSystem::IsMouseCaptured() const {
    return impl_->capture_state.mouse;
}

const IKeyboardDevice* InputSystem::GetKeyboard() const {
    return &impl_->keyboard;
}

const IMouseDevice* InputSystem::GetMouse() const {
    return &impl_->mouse;
}

std::vector<const IInputDevice*> InputSystem::GetDevices() const {
    return {&impl_->keyboard, &impl_->mouse};
}

InputActionMap& InputSystem::CreateActionMap(std::string name) {
    impl_->action_maps.push_back(
        std::make_unique<InputActionMap>(std::move(name)));
    return *impl_->action_maps.back();
}

InputActionMap* InputSystem::FindActionMap(std::string_view name) {
    const auto it = std::find_if(
        impl_->action_maps.begin(), impl_->action_maps.end(),
        [name](const auto& action_map) {
            return action_map->GetName() == name;
        });
    return it == impl_->action_maps.end() ? nullptr : it->get();
}

const InputActionMap* InputSystem::FindActionMap(std::string_view name) const {
    const auto it = std::find_if(
        impl_->action_maps.begin(), impl_->action_maps.end(),
        [name](const auto& action_map) {
            return action_map->GetName() == name;
        });
    return it == impl_->action_maps.end() ? nullptr : it->get();
}

InputActionMap& InputSystem::ConfigureDefaultActions(
    const DefaultInputActionConfig& config) {
    InputActionMap* map = FindActionMap(DefaultInputActions::kMap);
    if (!map) {
        map = &CreateActionMap(std::string(DefaultInputActions::kMap));
    }
    const auto configure = [map](
        std::string_view name, InputActionValueType type,
        const std::vector<InputBinding>& bindings) {
        InputAction* action = map->FindAction(name);
        if (!action) {
            action = &map->AddAction(std::string(name), type);
        }
        action->SetBindings(bindings);
    };
    configure(DefaultInputActions::kMove, InputActionValueType::Axis2D,
              config.move);
    configure(DefaultInputActions::kElevate, InputActionValueType::Axis1D,
              config.elevate);
    configure(DefaultInputActions::kLook, InputActionValueType::Axis2D,
              config.look);
    configure(DefaultInputActions::kZoom, InputActionValueType::Axis2D,
              config.zoom);
    configure(DefaultInputActions::kJump, InputActionValueType::Button,
              config.jump);
    configure(DefaultInputActions::kSprint, InputActionValueType::Button,
              config.sprint);
    configure(DefaultInputActions::kPrimary, InputActionValueType::Button,
              config.primary);
    configure(DefaultInputActions::kSecondary, InputActionValueType::Button,
              config.secondary);
    configure(DefaultInputActions::kPause, InputActionValueType::Button,
              config.pause);
    map->Enable();
    return *map;
}

}  // namespace leisure
