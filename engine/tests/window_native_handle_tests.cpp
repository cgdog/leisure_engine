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

} // namespace
} // namespace leisure
