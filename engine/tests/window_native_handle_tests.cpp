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
