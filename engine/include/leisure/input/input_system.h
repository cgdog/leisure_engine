#pragma once

#include "leisure/input/input_action.h"
#include "leisure/input/input_events.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {

struct InputCaptureState {
    bool keyboard = false;
    bool mouse = false;
};

/**
 * @brief Central input hub for device state and device-independent actions.
 */
class InputSystem {
public:
    InputSystem();
    ~InputSystem();

    InputSystem(const InputSystem&) = delete;
    InputSystem& operator=(const InputSystem&) = delete;

    void BeginFrame();
    void Update();

    void ProcessEvent(const KeyEvent& event);
    void ProcessEvent(const MouseButtonEvent& event);
    void ProcessEvent(const MouseMoveEvent& event);
    void ProcessEvent(const MouseScrollEvent& event);
    void ProcessEvent(const TextInputEvent& event);
    void ProcessEvent(const TextCompositionEvent& event);

    std::vector<std::string> ConsumeTextInput();
    std::vector<TextCompositionEvent> ConsumeTextComposition();

    void SetCaptureState(InputCaptureState capture_state);
    InputCaptureState GetCaptureState() const;
    bool IsKeyboardCaptured() const;
    bool IsMouseCaptured() const;

    const IKeyboardDevice* GetKeyboard() const;
    const IMouseDevice* GetMouse() const;
    std::vector<const IInputDevice*> GetDevices() const;

    InputActionMap& CreateActionMap(std::string name);
    InputActionMap* FindActionMap(std::string_view name);
    const InputActionMap* FindActionMap(std::string_view name) const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace leisure
