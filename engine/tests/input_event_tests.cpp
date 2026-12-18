#include <leisure/events/event_bus.h>
#include <leisure/input/input_system.h>
#include <leisure/ui/overlay_ui.h>

#include "../src/ui/overlay_input.h"

#include <atomic>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

struct ScoreEvent {
    int value = 0;
};

struct MessageEvent {
    int value = 0;
};

TEST(EventBusTest, PublishesOnlyMatchingEventType) {
    EventBus events;
    int score_total = 0;
    int message_total = 0;

    auto score_subscription =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent& event) {
            score_total += event.value;
        });
    auto message_subscription =
        events.Subscribe<MessageEvent>([&](const MessageEvent& event) {
            message_total += event.value;
        });

    events.Publish(ScoreEvent{.value = 3});
    events.Publish(MessageEvent{.value = 7});

    EXPECT_EQ(score_total, 3);
    EXPECT_EQ(message_total, 7);
}

TEST(EventBusTest, SubscriptionResetUnsubscribesListener) {
    EventBus events;
    int call_count = 0;

    auto subscription =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            ++call_count;
        });

    events.Publish(ScoreEvent{});
    subscription.Reset();
    events.Publish(ScoreEvent{});

    EXPECT_EQ(call_count, 1);
}

TEST(EventBusTest, UnsubscribeDuringPublishAffectsNextPublish) {
    EventBus events;
    int call_count = 0;
    EventSubscription subscription;
    subscription = events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
        ++call_count;
        subscription.Reset();
    });

    events.Publish(ScoreEvent{});
    events.Publish(ScoreEvent{});

    EXPECT_EQ(call_count, 1);
}

TEST(EventBusTest, PublishesListenersInSubscriptionOrder) {
    EventBus events;
    std::vector<int> calls;

    auto first =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            calls.push_back(1);
        });
    auto second =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            calls.push_back(2);
        });

    events.Publish(ScoreEvent{});

    EXPECT_EQ(calls, (std::vector<int>{1, 2}));
}

TEST(EventBusTest, ClearDuringPublishAffectsNextPublish) {
    EventBus events;
    std::vector<int> calls;

    auto first =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            calls.push_back(1);
            events.Clear();
        });
    auto second =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            calls.push_back(2);
        });

    events.Publish(ScoreEvent{});
    events.Publish(ScoreEvent{});

    EXPECT_EQ(calls, (std::vector<int>{1, 2}));
}

TEST(EventBusTest, ClearRemovesAllListeners) {
    EventBus events;
    int call_count = 0;

    auto subscription =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            ++call_count;
        });
    events.Clear();

    events.Publish(ScoreEvent{});

    EXPECT_EQ(call_count, 0);
}

TEST(EventBusTest, MovedSubscriptionOwnsUnsubscribe) {
    EventBus events;
    int call_count = 0;

    auto subscription =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent&) {
            ++call_count;
        });
    EventSubscription moved_subscription = std::move(subscription);
    EXPECT_FALSE(subscription);
    moved_subscription.Reset();

    events.Publish(ScoreEvent{});

    EXPECT_EQ(call_count, 0);
}

TEST(EventBusTest, PublishesFromMultipleThreads) {
    EventBus events;
    std::atomic<int> total = 0;
    auto subscription =
        events.Subscribe<ScoreEvent>([&](const ScoreEvent& event) {
            total.fetch_add(event.value, std::memory_order_relaxed);
        });

    constexpr int kThreadCount = 4;
    constexpr int kEventsPerThread = 64;
    std::vector<std::thread> threads;
    threads.reserve(kThreadCount);
    for (int thread_index = 0; thread_index < kThreadCount; ++thread_index) {
        threads.emplace_back([&events]() {
            for (int event_index = 0; event_index < kEventsPerThread;
                 ++event_index) {
                events.Publish(ScoreEvent{.value = 1});
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }

    EXPECT_EQ(total.load(std::memory_order_relaxed),
              kThreadCount * kEventsPerThread);
}

TEST(InputSystemTest, ButtonActionReportsPressHoldAndReleasePhases) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& jump =
        gameplay.AddAction("Jump", InputActionValueType::Button);
    jump.AddBinding(InputBinding::CreateKey(KeyCode::Space));
    gameplay.Enable();

    std::vector<InputActionPhase> phases;
    jump.AddCallback([&](const InputActionContext& context) {
        phases.push_back(context.phase);
    });

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();

    EXPECT_TRUE(jump.IsPressed());
    EXPECT_TRUE(jump.WasPressedThisFrame());
    EXPECT_FALSE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Performed);
    ASSERT_EQ(phases.size(), 2u);
    EXPECT_EQ(phases[0], InputActionPhase::Started);
    EXPECT_EQ(phases[1], InputActionPhase::Performed);

    input.BeginFrame();
    input.Update();

    EXPECT_TRUE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    EXPECT_FALSE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Performed);
    EXPECT_EQ(phases.size(), 2u);

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Release});
    input.Update();

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    EXPECT_TRUE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Canceled);
    ASSERT_EQ(phases.size(), 3u);
    EXPECT_EQ(phases[2], InputActionPhase::Canceled);
}

TEST(InputSystemTest, DisabledActionMapCancelsActiveActionsAndClearsState) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& jump =
        gameplay.AddAction("Jump", InputActionValueType::Button);
    jump.AddBinding(InputBinding::CreateKey(KeyCode::Space));
    gameplay.Enable();

    std::vector<InputActionPhase> phases;
    jump.AddCallback([&](const InputActionContext& context) {
        phases.push_back(context.phase);
    });

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();
    ASSERT_TRUE(jump.IsPressed());

    gameplay.Disable();

    EXPECT_FALSE(gameplay.IsEnabled());
    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    EXPECT_TRUE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Canceled);
    ASSERT_EQ(phases.size(), 3u);
    EXPECT_EQ(phases[2], InputActionPhase::Canceled);

    gameplay.Disable();

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    EXPECT_TRUE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Canceled);
    EXPECT_EQ(phases.size(), 3u);

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Release});
    input.Update();

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Waiting);

    gameplay.Enable();
    input.BeginFrame();
    input.Update();

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Waiting);
}

TEST(InputSystemTest, RebindingActiveActionCancelsOldBindingAndUsesNewOne) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& jump =
        gameplay.AddAction("Jump", InputActionValueType::Button);
    jump.AddBinding(InputBinding::CreateKey(KeyCode::Space));
    gameplay.Enable();

    std::vector<InputActionPhase> phases;
    jump.AddCallback([&](const InputActionContext& context) {
        phases.push_back(context.phase);
    });

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();
    ASSERT_TRUE(jump.IsPressed());

    jump.SetBindings({InputBinding::CreateKey(KeyCode::Enter)});

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    EXPECT_TRUE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Canceled);
    ASSERT_EQ(jump.GetBindings().size(), 1u);
    EXPECT_EQ(jump.GetBindings()[0].key, KeyCode::Enter);
    ASSERT_EQ(phases.size(), 3u);
    EXPECT_EQ(phases[2], InputActionPhase::Canceled);

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Release});
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Waiting);

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Enter,
                 .action = InputButtonAction::Press});
    input.Update();

    EXPECT_TRUE(jump.IsPressed());
    EXPECT_TRUE(jump.WasPressedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Performed);
}

TEST(InputSystemTest, ButtonActionCanUseKeyboardAndMouseBindings) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& fire =
        gameplay.AddAction("Fire", InputActionValueType::Button);
    fire.AddBinding(InputBinding::CreateKey(KeyCode::Space));
    fire.AddBinding(InputBinding::CreateMouseButton(MouseButton::Left));
    gameplay.Enable();

    const std::vector<const IInputDevice*> devices = input.GetDevices();
    ASSERT_EQ(devices.size(), 2u);
    EXPECT_EQ(devices[0]->GetType(), InputDeviceType::Keyboard);
    EXPECT_EQ(devices[1]->GetType(), InputDeviceType::Mouse);

    input.BeginFrame();
    input.ProcessEvent(
        MouseButtonEvent{.button = MouseButton::Left,
                         .action = InputButtonAction::Press});
    input.Update();

    EXPECT_TRUE(fire.IsPressed());
    EXPECT_TRUE(fire.WasPressedThisFrame());
    EXPECT_FLOAT_EQ(fire.ReadValue().AsFloat(), 1.0f);

    input.BeginFrame();
    input.ProcessEvent(
        MouseButtonEvent{.button = MouseButton::Left,
                         .action = InputButtonAction::Release});
    input.Update();

    EXPECT_FALSE(fire.IsPressed());
    EXPECT_TRUE(fire.WasReleasedThisFrame());

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();

    EXPECT_TRUE(fire.IsPressed());
    EXPECT_TRUE(fire.WasPressedThisFrame());
    EXPECT_FLOAT_EQ(fire.ReadValue().AsFloat(), 1.0f);
}

TEST(InputSystemTest, KeyboardVector2NormalizesDigitalDiagonal) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& move =
        gameplay.AddAction("Move", InputActionValueType::Axis2D);
    move.AddBinding(InputBinding::CreateKeyboardVector2(
        KeyCode::W, KeyCode::S, KeyCode::A, KeyCode::D));
    gameplay.Enable();

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::W,
                 .action = InputButtonAction::Press});
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::D,
                 .action = InputButtonAction::Press});
    input.Update();

    const Vec2 value = move.ReadValue().AsVector2();
    EXPECT_NEAR(value.x, 0.70710677f, 0.00001f);
    EXPECT_NEAR(value.y, 0.70710677f, 0.00001f);
}

TEST(InputSystemTest, CreatesEnabledDefaultGameplayActions) {
    InputSystem input;
    InputActionMap* map = input.FindActionMap(DefaultInputActions::kMap);
    ASSERT_NE(map, nullptr);
    EXPECT_TRUE(map->IsEnabled());

    InputAction* move = map->FindAction(DefaultInputActions::kMove);
    InputAction* jump = map->FindAction(DefaultInputActions::kJump);
    InputAction* look = map->FindAction(DefaultInputActions::kLook);
    ASSERT_NE(move, nullptr);
    ASSERT_NE(jump, nullptr);
    ASSERT_NE(look, nullptr);
    EXPECT_EQ(move->GetValueType(), InputActionValueType::Axis2D);
    EXPECT_EQ(jump->GetValueType(), InputActionValueType::Button);

    input.BeginFrame();
    input.ProcessEvent(KeyEvent{
        .key = KeyCode::W, .action = InputButtonAction::Press});
    input.ProcessEvent(KeyEvent{
        .key = KeyCode::D, .action = InputButtonAction::Press});
    input.ProcessEvent(KeyEvent{
        .key = KeyCode::Space, .action = InputButtonAction::Press});
    input.Update();

    EXPECT_NEAR(move->ReadValue().AsVector2().x, 0.70710677f, 0.00001f);
    EXPECT_NEAR(move->ReadValue().AsVector2().y, 0.70710677f, 0.00001f);
    EXPECT_TRUE(jump->WasPressedThisFrame());
}

TEST(InputSystemTest, DefaultActionsCanBeDisabledOrReconfigured) {
    InputSystemConfig disabled_config;
    disabled_config.enable_default_actions = false;
    InputSystem disabled_input(disabled_config);
    EXPECT_EQ(disabled_input.FindActionMap(DefaultInputActions::kMap),
              nullptr);

    DefaultInputActionConfig bindings;
    bindings.jump = {InputBinding::CreateKey(KeyCode::Enter)};
    InputActionMap& map = disabled_input.ConfigureDefaultActions(bindings);
    const InputAction* jump = map.FindAction(DefaultInputActions::kJump);
    ASSERT_NE(jump, nullptr);
    ASSERT_EQ(jump->GetBindings().size(), 1u);
    EXPECT_EQ(jump->GetBindings().front().key, KeyCode::Enter);
}

TEST(InputSystemTest, RawTransitionsKeepOrderThroughCaptureWithoutRepeats) {
    InputSystem input;
    input.BeginFrame();
    const auto shift = ToMask(InputModifier::Shift);
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Release});
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Press, shift});
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Repeat});
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Press});
    EXPECT_TRUE(input.GetKeyboard()->WasKeyPressedThisFrame(KeyCode::Tab));
    input.SetCaptureState({.keyboard = true});
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Release});
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Press});
    input.ProcessEvent(KeyEvent{KeyCode::Tab, InputButtonAction::Release, shift});
    input.SetCaptureState({});
    const auto edges = input.GetKeyTransitions();
    ASSERT_EQ(edges.size(), 4u);
    EXPECT_EQ(edges[0].modifiers, shift);
    EXPECT_EQ(edges[1].action, InputButtonAction::Release);
    EXPECT_EQ(edges[2].modifiers, 0u);
    EXPECT_EQ(edges[3].modifiers, shift);
    UiInputFrame frame;
    detail::AppendOverlayKeyEvents(input, frame);
    input.BeginFrame();
    EXPECT_TRUE(input.GetKeyTransitions().empty());
    ASSERT_EQ(frame.key_events.size(), 4u);
    EXPECT_EQ(frame.key_events[0].modifiers, shift);
    EXPECT_EQ(frame.key_events[3].type, UiKeyEventType::Up);
    EXPECT_EQ(frame.key_events[3].modifiers, shift);
}

TEST(InputSystemTest, OverlayKeepsBothTapsAndSubmitsAfterTabInTheSameFrame) {
    InputSystem input;
    UiContext ui;
    ui.SetViewportSize(Vec2(640, 480));
    std::string log;
    for (const auto* id : {"previous", "confirm"}) {
        const auto button = ui.CreateButton(id);
        ui.Tree().AddChild(ui.Tree().GetRoot(), button);
        ui.SetFocusable(button, true);
        ui.SetCommand(button, id);
        ui.Commands().Register(id, [&, id](const CommandContext&) { log += id; });
    }
    input.BeginFrame();
    for (const auto key : {KeyCode::Tab, KeyCode::Enter, KeyCode::Enter,
                           KeyCode::Tab, KeyCode::Enter}) {
        input.ProcessEvent(KeyEvent{key, InputButtonAction::Press});
        input.ProcessEvent(KeyEvent{key, InputButtonAction::Release});
    }
    UiInputFrame frame;
    detail::AppendOverlayKeyEvents(input, frame);
    EXPECT_TRUE(ui.ProcessInput(frame).keyboard_consumed);
    EXPECT_EQ(log, "previouspreviousconfirm");
    input.BeginFrame();
    UiInputFrame next;
    detail::AppendOverlayKeyEvents(input, next);
    ui.ProcessInput(next);
    EXPECT_EQ(log, "previouspreviousconfirm");
}

TEST(InputSystemTest, KeyboardEventsRememberFrameModifiers) {
    InputSystem input;

    input.BeginFrame();
    input.ProcessEvent(KeyEvent{
        .key = KeyCode::Tab,
        .action = InputButtonAction::Press,
        .modifiers =
            ToMask(InputModifier::Shift) | ToMask(InputModifier::Control),
    });
    input.Update();

    const IKeyboardDevice* keyboard = input.GetKeyboard();
    ASSERT_NE(keyboard, nullptr);
    EXPECT_TRUE(keyboard->WasKeyPressedThisFrame(KeyCode::Tab));
    EXPECT_EQ(
        keyboard->GetPressedModifiersThisFrame(KeyCode::Tab),
        ToMask(InputModifier::Shift) | ToMask(InputModifier::Control));

    input.BeginFrame();
    EXPECT_FALSE(keyboard->WasKeyPressedThisFrame(KeyCode::Tab));
    EXPECT_EQ(keyboard->GetPressedModifiersThisFrame(KeyCode::Tab), 0u);

    input.ProcessEvent(KeyEvent{
        .key = KeyCode::Tab,
        .action = InputButtonAction::Release,
        .modifiers = ToMask(InputModifier::Alt),
    });
    input.Update();

    EXPECT_TRUE(keyboard->WasKeyReleasedThisFrame(KeyCode::Tab));
    EXPECT_EQ(
        keyboard->GetReleasedModifiersThisFrame(KeyCode::Tab),
        ToMask(InputModifier::Alt));
}

TEST(InputSystemTest, MouseDeltaActionResetsEachFrame) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& look =
        gameplay.AddAction("Look", InputActionValueType::Axis2D);
    look.AddBinding(InputBinding::CreateMouseDelta());
    gameplay.Enable();

    input.BeginFrame();
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(10.0f, 10.0f)});
    input.Update();

    Vec2 value = look.ReadValue().AsVector2();
    EXPECT_FLOAT_EQ(value.x, 0.0f);
    EXPECT_FLOAT_EQ(value.y, 0.0f);

    input.BeginFrame();
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(13.0f, 8.0f)});
    input.Update();

    value = look.ReadValue().AsVector2();
    EXPECT_FLOAT_EQ(value.x, 3.0f);
    EXPECT_FLOAT_EQ(value.y, -2.0f);

    input.BeginFrame();
    input.Update();

    value = look.ReadValue().AsVector2();
    EXPECT_FLOAT_EQ(value.x, 0.0f);
    EXPECT_FLOAT_EQ(value.y, 0.0f);
}

TEST(InputSystemTest, KeyboardCaptureCancelsAndSuppressesActions) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& jump =
        gameplay.AddAction("Jump", InputActionValueType::Button);
    jump.AddBinding(InputBinding::CreateKey(KeyCode::Space));
    gameplay.Enable();

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();
    ASSERT_TRUE(jump.IsPressed());

    input.BeginFrame();
    input.SetCaptureState(InputCaptureState{.keyboard = true});
    input.Update();

    EXPECT_TRUE(input.IsKeyboardCaptured());
    EXPECT_FALSE(jump.IsPressed());
    EXPECT_TRUE(jump.WasReleasedThisFrame());
    EXPECT_EQ(jump.GetPhase(), InputActionPhase::Canceled);

    // Capture does not manufacture a physical release; feed the real edge
    // before the user presses Space again inside the UI.
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Release});
    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();

    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());
    const IKeyboardDevice* keyboard = input.GetKeyboard();
    ASSERT_NE(keyboard, nullptr);
    EXPECT_TRUE(keyboard->WasKeyPressedThisFrame(KeyCode::Space));
    EXPECT_TRUE(keyboard->IsKeyDown(KeyCode::Space));

    input.BeginFrame();
    input.SetCaptureState(InputCaptureState{});
    input.Update();

    EXPECT_FALSE(input.IsKeyboardCaptured());
    EXPECT_FALSE(jump.IsPressed());
    EXPECT_FALSE(jump.WasPressedThisFrame());

    input.BeginFrame();
    input.ProcessEvent(
        KeyEvent{.key = KeyCode::Space,
                 .action = InputButtonAction::Press});
    input.Update();

    EXPECT_TRUE(jump.IsPressed());
    EXPECT_TRUE(jump.WasPressedThisFrame());
}

TEST(InputSystemTest, CaptureTransitionPreservesRawKeyboardEdgesAndModifiers) {
    InputSystem input;
    const IKeyboardDevice* keyboard = input.GetKeyboard();
    const auto control = ToMask(InputModifier::Control);

    input.BeginFrame();
    input.ProcessEvent(KeyEvent{
        .key = KeyCode::S, .action = InputButtonAction::Press,
        .modifiers = control});
    input.SetCaptureState({.keyboard = true});
    input.Update();
    EXPECT_TRUE(keyboard->IsKeyDown(KeyCode::S));
    EXPECT_TRUE(keyboard->WasKeyPressedThisFrame(KeyCode::S));
    EXPECT_EQ(keyboard->GetPressedModifiersThisFrame(KeyCode::S), control);

    input.BeginFrame();
    input.ProcessEvent(KeyEvent{
        .key = KeyCode::S, .action = InputButtonAction::Release,
        .modifiers = control});
    input.SetCaptureState({});
    input.Update();
    EXPECT_FALSE(keyboard->IsKeyDown(KeyCode::S));
    EXPECT_TRUE(keyboard->WasKeyReleasedThisFrame(KeyCode::S));
    EXPECT_EQ(keyboard->GetReleasedModifiersThisFrame(KeyCode::S), control);
}

TEST(InputSystemTest, CaptureTransitionPreservesRawMouseAndSuppressesReplay) {
    InputSystem input;
    auto& gameplay = input.CreateActionMap("Gameplay");
    auto& fire = gameplay.AddAction("Fire", InputActionValueType::Button);
    fire.AddBinding(InputBinding::CreateMouseButton(MouseButton::Left));
    gameplay.Enable();
    const IMouseDevice* mouse = input.GetMouse();

    input.BeginFrame();
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(10, 10)});
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Press});
    input.Update();
    ASSERT_TRUE(fire.IsPressed());

    // This is the engine order: platform release, previous frame's UI capture
    // ownership, action update, then raw input consumed by retained OverlayUI.
    input.BeginFrame();
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Release});
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(14, 13)});
    input.ProcessEvent(MouseScrollEvent{.offset = Vec2(0, 2)});
    input.SetCaptureState({.mouse = true});
    input.Update();
    EXPECT_FALSE(mouse->IsButtonDown(MouseButton::Left));
    EXPECT_TRUE(mouse->WasButtonReleasedThisFrame(MouseButton::Left));
    EXPECT_EQ(mouse->GetDelta(), Vec2(4, 3));
    EXPECT_EQ(mouse->GetScrollDelta(), Vec2(0, 2));
    EXPECT_TRUE(fire.WasReleasedThisFrame());
    EXPECT_FALSE(fire.IsPressed());

    input.BeginFrame();
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Press});
    input.Update();
    EXPECT_TRUE(mouse->IsButtonDown(MouseButton::Left));
    EXPECT_FALSE(fire.IsPressed());

    input.BeginFrame();
    input.SetCaptureState({});
    input.Update();
    EXPECT_TRUE(mouse->IsButtonDown(MouseButton::Left));
    EXPECT_FALSE(fire.IsPressed());
    EXPECT_FALSE(fire.WasPressedThisFrame());

    input.BeginFrame();
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Release});
    input.Update();
    input.BeginFrame();
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Press});
    input.Update();
    EXPECT_TRUE(fire.WasPressedThisFrame());
}

TEST(InputSystemTest, RetainedClickSurvivesCaptureOnItsReleaseFrame) {
    InputSystem input;
    UiContext ui;
    ui.SetViewportSize(Vec2(640, 480));
    auto button = ui.CreateButton("Sculpt");
    LayoutStyle layout;
    layout.width = UiLength::Px(120);
    layout.height = UiLength::Px(40);
    ui.SetLayout(button, layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    ui.SetCommand(button, "sculpt");
    int commands = 0;
    ui.Commands().Register("sculpt", [&](const CommandContext&) { ++commands; });
    const auto overlay_input = [&]() {
        const auto* mouse = input.GetMouse();
        UiInputFrame frame;
        frame.pointer_events.push_back(UiPointerEvent{
            .type = UiPointerEventType::Move,
            .position = mouse->GetPosition()});
        if (mouse->WasButtonPressedThisFrame(MouseButton::Left)) {
            frame.pointer_events.push_back(UiPointerEvent{
                .type = UiPointerEventType::Down,
                .position = mouse->GetPosition(),
                .button = MouseButton::Left});
        }
        if (mouse->WasButtonReleasedThisFrame(MouseButton::Left)) {
            frame.pointer_events.push_back(UiPointerEvent{
                .type = UiPointerEventType::Up,
                .position = mouse->GetPosition(),
                .button = MouseButton::Left});
        }
        ui.ProcessInput(frame);
    };

    input.BeginFrame();
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(10, 10)});
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Press});
    input.SetCaptureState({.keyboard = ui.WantsKeyboardCapture(),
                           .mouse = ui.WantsPointerCapture()});
    input.Update();
    overlay_input();
    EXPECT_EQ(commands, 0);
    ASSERT_TRUE(ui.WantsPointerCapture());

    input.BeginFrame();
    input.ProcessEvent(MouseButtonEvent{
        .button = MouseButton::Left, .action = InputButtonAction::Release});
    input.SetCaptureState({.keyboard = ui.WantsKeyboardCapture(),
                           .mouse = ui.WantsPointerCapture()});
    input.Update();
    overlay_input();
    EXPECT_EQ(commands, 1);
}

TEST(InputSystemTest, TextInputEventsAreConsumedOncePerFrame) {
    InputSystem input;

    input.BeginFrame();
    input.ProcessEvent(TextInputEvent{.utf8 = "A"});
    input.ProcessEvent(TextInputEvent{.utf8 = "中"});

    std::vector<std::string> text = input.ConsumeTextInput();
    EXPECT_EQ(text, (std::vector<std::string>{"A", "中"}));
    EXPECT_TRUE(input.ConsumeTextInput().empty());

    input.BeginFrame();
    EXPECT_TRUE(input.ConsumeTextInput().empty());
}

TEST(InputSystemTest, TextCompositionEventsAreConsumedOncePerFrame) {
    InputSystem input;

    input.BeginFrame();
    input.ProcessEvent(TextCompositionEvent{
        .type = TextCompositionEventType::Update,
        .utf8 = "zhong",
    });
    input.ProcessEvent(TextCompositionEvent{
        .type = TextCompositionEventType::Commit,
        .utf8 = "中",
    });

    std::vector<TextCompositionEvent> composition =
        input.ConsumeTextComposition();
    ASSERT_EQ(composition.size(), 2u);
    EXPECT_EQ(composition[0].type, TextCompositionEventType::Update);
    EXPECT_EQ(composition[0].utf8, "zhong");
    EXPECT_EQ(composition[1].type, TextCompositionEventType::Commit);
    EXPECT_EQ(composition[1].utf8, "中");
    EXPECT_TRUE(input.ConsumeTextComposition().empty());

    input.BeginFrame();
    EXPECT_TRUE(input.ConsumeTextComposition().empty());
}

TEST(InputSystemTest, TextInputIsPreservedWhileKeyboardCaptured) {
    InputSystem input;

    input.BeginFrame();
    input.SetCaptureState(InputCaptureState{.keyboard = true});
    input.ProcessEvent(TextInputEvent{.utf8 = "Ω"});
    input.ProcessEvent(TextCompositionEvent{
        .type = TextCompositionEventType::Update,
        .utf8 = "omega",
    });

    std::vector<std::string> text = input.ConsumeTextInput();
    EXPECT_EQ(text, (std::vector<std::string>{"Ω"}));
    std::vector<TextCompositionEvent> composition =
        input.ConsumeTextComposition();
    ASSERT_EQ(composition.size(), 1u);
    EXPECT_EQ(composition[0].type, TextCompositionEventType::Update);
    EXPECT_EQ(composition[0].utf8, "omega");
}

TEST(InputSystemTest, MouseCaptureFiltersGameplayButPreservesPosition) {
    InputSystem input;
    InputActionMap& gameplay = input.CreateActionMap("Gameplay");
    InputAction& look =
        gameplay.AddAction("Look", InputActionValueType::Axis2D);
    look.AddBinding(InputBinding::CreateMouseDelta());
    InputAction& zoom =
        gameplay.AddAction("Zoom", InputActionValueType::Axis2D);
    zoom.AddBinding(InputBinding::CreateMouseScroll());
    InputAction& fire =
        gameplay.AddAction("Fire", InputActionValueType::Button);
    fire.AddBinding(InputBinding::CreateMouseButton(MouseButton::Left));
    gameplay.Enable();

    input.BeginFrame();
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(10.0f, 10.0f)});
    input.Update();

    input.BeginFrame();
    input.SetCaptureState(InputCaptureState{.mouse = true});
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(20.0f, 15.0f)});
    input.ProcessEvent(
        MouseButtonEvent{.button = MouseButton::Left,
                         .action = InputButtonAction::Press});
    input.ProcessEvent(MouseScrollEvent{.offset = Vec2(0.0f, 3.0f)});
    input.Update();

    EXPECT_TRUE(input.IsMouseCaptured());
    EXPECT_FALSE(fire.IsPressed());
    EXPECT_FALSE(fire.WasPressedThisFrame());
    Vec2 value = look.ReadValue().AsVector2();
    EXPECT_FLOAT_EQ(value.x, 0.0f);
    EXPECT_FLOAT_EQ(value.y, 0.0f);
    value = zoom.ReadValue().AsVector2();
    EXPECT_FLOAT_EQ(value.x, 0.0f);
    EXPECT_FLOAT_EQ(value.y, 0.0f);
    const IMouseDevice* mouse = input.GetMouse();
    ASSERT_NE(mouse, nullptr);
    EXPECT_FLOAT_EQ(mouse->GetPosition().x, 20.0f);
    EXPECT_FLOAT_EQ(mouse->GetPosition().y, 15.0f);

    input.BeginFrame();
    input.SetCaptureState(InputCaptureState{});
    input.ProcessEvent(MouseMoveEvent{.position = Vec2(23.0f, 13.0f)});
    input.Update();

    EXPECT_FALSE(input.IsMouseCaptured());
    value = look.ReadValue().AsVector2();
    EXPECT_FLOAT_EQ(value.x, 3.0f);
    EXPECT_FLOAT_EQ(value.y, -2.0f);
}

}  // namespace
}  // namespace leisure
