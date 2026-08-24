#include <leisure/core/engine.h>
#include <leisure/events/event_bus.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <leisure/core/logger.h>

using namespace leisure;

int main() {
    EngineConfig config;
    config.window_title = "Leisure Engine - Input System";
    config.window_width = 960;
    config.window_height = 600;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    InputSystem* input = engine.GetInputSystem();
    EventBus* events = engine.GetEventBus();
    Scene* scene = engine.GetScene();

    InputActionMap* gameplay =
        input->FindActionMap(DefaultInputActions::kMap);
    if (!gameplay) return -1;
    InputAction* move = gameplay->FindAction(DefaultInputActions::kMove);
    InputAction* look = gameplay->FindAction(DefaultInputActions::kLook);
    InputAction* zoom = gameplay->FindAction(DefaultInputActions::kZoom);
    InputAction* fire = gameplay->FindAction(DefaultInputActions::kPrimary);
    InputAction* quit = gameplay->FindAction(DefaultInputActions::kPause);
    if (!move || !look || !zoom || !fire || !quit) return -1;

    // Default actions remain fully rebindable/customizable at runtime.
    fire->AddBinding(InputBinding::CreateKey(KeyCode::Space));

    int performed_count = 0;
    fire->AddCallback([&](const InputActionContext& context) {
        if (context.phase == InputActionPhase::Performed) {
            ++performed_count;
            LOG_INFO("Fire action performed");
        }
    });

    KeyCode last_key = KeyCode::Unknown;
    Vec2 last_scroll(0.0f);
    auto key_subscription =
        events->Subscribe<KeyEvent>([&](const KeyEvent& event) {
            if (event.action == InputButtonAction::Press) {
                last_key = event.key;
            }
        });
    auto scroll_subscription =
        events->Subscribe<MouseScrollEvent>(
            [&](const MouseScrollEvent& event) {
                last_scroll = event.offset;
            });

    ApplicationCallbacks application;
    application.on_tool_ui = ([&](ToolUI& ui) {
        const Vec2 move_value = move->ReadValue().AsVector2();
        const Vec2 look_value = look->ReadValue().AsVector2();
        const Vec2 zoom_value = zoom->ReadValue().AsVector2();
        const IMouseDevice* mouse = input->GetMouse();

        ui.SetNextWindowSize(560.0f, 390.0f);
        if (ui.BeginWindow("Input System")) {
            ui.Text("Device-independent actions and direct device state");
            ui.Separator();
            ui.Text("WASD: Move");
            ui.Text("Move mouse: Look");
            ui.Text("Mouse wheel / two-finger trackpad scroll: Zoom");
            ui.Text("Left mouse or Space: Fire");
            ui.Text("Escape: Quit");
            ui.Separator();
            ui.TextFormat("Move action: (%.2f, %.2f)",
                          move_value.x, move_value.y);
            ui.TextFormat("Look action: (%.2f, %.2f)",
                          look_value.x, look_value.y);
            ui.TextFormat("Zoom action: (%.3f, %.3f)",
                          zoom_value.x, zoom_value.y);
            const Vec2 mouse_position = mouse->GetPosition();
            ui.TextFormat("Mouse position: (%.1f, %.1f)",
                          mouse_position.x, mouse_position.y);
            ui.TextFormat("Fire performed count: %d", performed_count);
            ui.TextFormat("Last raw key enum: %d",
                          static_cast<int>(last_key));
            ui.TextFormat("Last raw scroll event: (%.3f, %.3f)",
                          last_scroll.x, last_scroll.y);
        }
        ui.EndWindow();
    });

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float) {
        if (quit->WasPressedThisFrame()) {
            engine.RequestShutdown();
        }
    });

    engine.Run(application);
    return 0;
}
