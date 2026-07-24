#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/rhi/rhi_swapchain.h>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(WindowNativeHandleTest, DefaultHandleIsInvalid) {
    const WindowNativeHandle handle;

    EXPECT_EQ(handle.type, WindowNativeHandleType::Unknown);
    EXPECT_EQ(handle.handle, nullptr);
    EXPECT_FALSE(handle.IsValid());
}

TEST(WindowNativeHandleTest, TypedNonNullHandleIsValid) {
    int sentinel = 0;
    const WindowNativeHandle handle{
        .type = WindowNativeHandleType::GLFW,
        .handle = &sentinel,
    };

    EXPECT_TRUE(handle.IsValid());
}

TEST(WindowNativeHandleTest, UnknownHandleTypeIsInvalidEvenWhenNonNull) {
    int sentinel = 0;
    const WindowNativeHandle handle{
        .type = WindowNativeHandleType::Unknown,
        .handle = &sentinel,
    };

    EXPECT_FALSE(handle.IsValid());
}

TEST(WindowDesktopContractTest, ValueTypesPreserveVirtualDesktopCoordinates) {
    const WindowBounds bounds{
        .x = -1920,
        .y = 120,
        .width = 420,
        .height = 260,
    };
    const DisplayInfo display{
        .id = R"(\\.\DISPLAY2)",
        .name = "Secondary",
        .bounds = {-1920, 0, 1920, 1080},
        .work_area = {-1920, 0, 1920, 1040},
        .content_scale_x = 1.5f,
        .content_scale_y = 1.5f,
        .primary = false,
    };
    const SystemPowerStatus power{
        .external_power = false,
        .battery_present = true,
        .battery_percent = 18,
        .battery_saver = true,
        .low_battery = true,
    };

    EXPECT_EQ(bounds.x, -1920);
    EXPECT_EQ(display.work_area.height, 1040);
    EXPECT_FLOAT_EQ(display.content_scale_x, 1.5f);
    EXPECT_EQ(power.battery_percent, 18);
    EXPECT_TRUE(power.low_battery);
}

TEST(WindowDesktopContractTest, TrayMenuCarriesStableCommandsAndSeparators) {
    TrayIconConfig tray;
    tray.visible = true;
    tray.primary_command_id = 41;
    tray.menu_items = {
        {.id = 41, .label = "Show fish"},
        {.type = TrayMenuItemType::Separator},
        {.id = 99, .label = "Exit", .enabled = false, .checked = true},
    };

    EXPECT_EQ(tray.menu_items.size(), 3u);
    EXPECT_EQ(tray.menu_items.front().id, 41u);
    EXPECT_EQ(tray.menu_items[1].type, TrayMenuItemType::Separator);
    EXPECT_FALSE(tray.menu_items.back().enabled);
    EXPECT_TRUE(tray.menu_items.back().checked);
}

TEST(RHINativeSurfaceTest, DefaultSurfaceIsInvalid) {
    const RHINativeSurface surface;

    EXPECT_EQ(surface.type, RHINativeSurfaceType::Unknown);
    EXPECT_EQ(surface.handle, nullptr);
    EXPECT_FALSE(surface.IsValid());
}

TEST(RHINativeSurfaceTest, TypedNonNullSurfaceIsValid) {
    int sentinel = 0;
    const RHINativeSurface surface{
        .type = RHINativeSurfaceType::GLFW,
        .handle = &sentinel,
    };

    EXPECT_TRUE(surface.IsValid());
}

TEST(RHINativeSurfaceTest, UnknownSurfaceTypeIsInvalidEvenWhenNonNull) {
    int sentinel = 0;
    const RHINativeSurface surface{
        .type = RHINativeSurfaceType::Unknown,
        .handle = &sentinel,
    };

    EXPECT_FALSE(surface.IsValid());
}

TEST(WindowConfigTest, OwnedWindowsAreVisibleByDefault) {
    const WindowConfig config;
    EXPECT_TRUE(config.visible);
}

TEST(ExternalSurfaceWindowTest, PreservesHostHandleAndPublishesResize) {
    int sentinel = 0;
    WindowConfig config;
    config.width = 640;
    config.height = 360;
    config.external_surface_type = WindowNativeHandleType::MacOSMetalLayer;
    config.external_surface = &sentinel;
    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    EXPECT_FALSE(window->IsMinimized());
    EXPECT_EQ(window->GetActivationPolicy(),
              WindowActivationPolicy::Normal);
    EXPECT_EQ(window->GetBounds(), std::nullopt);
    EXPECT_TRUE(window->GetDisplays().empty());
    EXPECT_EQ(window->QueryUserAttentionState(), std::nullopt);
    EXPECT_EQ(window->QuerySystemPowerStatus(), std::nullopt);
    EXPECT_EQ(window->GetNativeHandle().type,
              WindowNativeHandleType::MacOSMetalLayer);
    EXPECT_EQ(window->GetNativeHandle().handle, &sentinel);
    // External-surface hosts own their native input-method integration. The
    // generic calls must remain safe no-ops so retained UI can use one window
    // contract across desktop and embedded surfaces.
    window->SetTextInputArea(TextInputArea{
        .x = 12,
        .y = 24,
        .width = 180,
        .height = 28,
        .cursor_offset = 40,
    });
    window->SetTextInputActive(true);
    window->SetTextInputArea(std::nullopt);
    window->SetTextInputActive(false);
    int callback_width = 0;
    int callback_height = 0;
    window->SetResizeCallback([&](int width, int height) {
        callback_width = width;
        callback_height = height;
    });
    EXPECT_TRUE(window->SetExternalSurfaceSize(500, 250, 1000, 500));
    EXPECT_EQ(window->GetContentWidth(), 500);
    EXPECT_EQ(window->GetFramebufferWidth(), 1000);
    EXPECT_EQ(callback_width, 1000);
    EXPECT_EQ(callback_height, 500);
}

TEST(EngineWindowModeTest, UninitializedEngineRejectsRuntimeModeChanges) {
    Engine engine;

    EXPECT_EQ(engine.GetWindowMode(), WindowMode::Windowed);
    EXPECT_FALSE(engine.IsFullscreen());
    EXPECT_FALSE(engine.SetFullscreen(true));
    EXPECT_FALSE(engine.SetWindowMode(WindowMode::BorderlessFullscreen));
}

} // namespace
} // namespace leisure
