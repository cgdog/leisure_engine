#pragma once

#include "leisure/input/input_action.h"
#include "leisure/input/input_events.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {

/** Stable names for the built-in gameplay action map and actions. */
namespace DefaultInputActions {
inline constexpr std::string_view kMap = "DefaultGameplay";
inline constexpr std::string_view kMove = "Move";
inline constexpr std::string_view kElevate = "Elevate";
inline constexpr std::string_view kLook = "Look";
inline constexpr std::string_view kZoom = "Zoom";
inline constexpr std::string_view kJump = "Jump";
inline constexpr std::string_view kSprint = "Sprint";
inline constexpr std::string_view kPrimary = "PrimaryAction";
inline constexpr std::string_view kSecondary = "SecondaryAction";
inline constexpr std::string_view kPause = "Pause";
}  // namespace DefaultInputActions

/** Bindings used to create the built-in gameplay actions. */
struct DefaultInputActionConfig {
    std::vector<InputBinding> move = {InputBinding::CreateKeyboardVector2(
        KeyCode::W, KeyCode::S, KeyCode::A, KeyCode::D)};
    std::vector<InputBinding> elevate = {
        InputBinding::CreateKeyboardAxis1D(KeyCode::E, KeyCode::Q)};
    std::vector<InputBinding> look = {InputBinding::CreateMouseDelta()};
    std::vector<InputBinding> zoom = {
        InputBinding::CreateMouseScroll(),
        InputBinding::CreateKey(KeyCode::Equal, 1.0f),
        InputBinding::CreateKey(KeyCode::Minus, -1.0f)};
    std::vector<InputBinding> jump = {
        InputBinding::CreateKey(KeyCode::Space)};
    std::vector<InputBinding> sprint = {
        InputBinding::CreateKey(KeyCode::LeftShift)};
    std::vector<InputBinding> primary = {
        InputBinding::CreateMouseButton(MouseButton::Left)};
    std::vector<InputBinding> secondary = {
        InputBinding::CreateMouseButton(MouseButton::Right)};
    std::vector<InputBinding> pause = {
        InputBinding::CreateKey(KeyCode::Escape)};
};

/** InputSystem startup settings. */
struct InputSystemConfig {
    /** Creates and enables the built-in gameplay action map. */
    bool enable_default_actions = true;
    /** Initial bindings for the built-in gameplay action map. */
    DefaultInputActionConfig default_actions;
};

struct InputCaptureState {
    bool keyboard = false;
    bool mouse = false;
};

/**
 * @brief Central input hub for device state and device-independent actions.
 */
class InputSystem {
public:
    /** Creates input devices and, by default, the built-in action map. */
    explicit InputSystem(const InputSystemConfig& config = {});
    ~InputSystem();

    InputSystem(const InputSystem&) = delete;
    InputSystem& operator=(const InputSystem&) = delete;

    /** Clears transient device/action state at the start of a frame. */
    void BeginFrame();
    /** Evaluates enabled action maps from the latest device state. */
    void Update();

    /** Feeds a platform keyboard event into device and action state. */
    void ProcessEvent(const KeyEvent& event);
    /** Feeds a platform mouse-button event into device and action state. */
    void ProcessEvent(const MouseButtonEvent& event);
    /** Feeds an absolute pointer-move event into device and action state. */
    void ProcessEvent(const MouseMoveEvent& event);
    /** Feeds a scroll event into device and action state. */
    void ProcessEvent(const MouseScrollEvent& event);
    /** Queues committed UTF-8 text for ConsumeTextInput. */
    void ProcessEvent(const TextInputEvent& event);
    /** Queues an IME composition event for ConsumeTextComposition. */
    void ProcessEvent(const TextCompositionEvent& event);

    /**
     * Raw keyboard transitions since BeginFrame, in arrival order. Repeats
     * and duplicate edges are ignored. Capture does not filter this stream.
     * The view is valid until the next keyboard ProcessEvent or BeginFrame.
     */
    std::span<const KeyEvent> GetKeyTransitions() const;

    /** Returns and clears committed UTF-8 text received this frame. */
    std::vector<std::string> ConsumeTextInput();
    /** Returns and clears text-composition events received this frame. */
    std::vector<TextCompositionEvent> ConsumeTextComposition();

    /**
     * Suppresses captured devices during action evaluation. Ownership changes
     * cancel action-facing held/transient state so releasing capture does not
     * replay input. Raw devices retain platform edges, held state, modifiers,
     * movement and scroll for UI processing later in the same frame.
     */
    void SetCaptureState(InputCaptureState capture_state);
    InputCaptureState GetCaptureState() const;
    bool IsKeyboardCaptured() const;
    bool IsMouseCaptured() const;

    /** Returns raw keyboard state for low-level or diagnostic use. */
    const IKeyboardDevice* GetKeyboard() const;
    /** Returns raw mouse state for low-level or diagnostic use. */
    const IMouseDevice* GetMouse() const;
    /** Returns every registered physical input device. */
    std::vector<const IInputDevice*> GetDevices() const;

    /** Creates an initially disabled custom action map. */
    InputActionMap& CreateActionMap(std::string name);
    /** Finds an action map by name, or returns nullptr. */
    InputActionMap* FindActionMap(std::string_view name);
    /** Finds an action map by name, or returns nullptr. */
    const InputActionMap* FindActionMap(std::string_view name) const;

    /** Creates or rebinds and enables the built-in gameplay action map. */
    InputActionMap& ConfigureDefaultActions(
        const DefaultInputActionConfig& config = {});

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
