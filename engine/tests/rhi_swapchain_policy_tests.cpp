#include "rhi/backend/vulkan/vulkan_swapchain_policy.h"

#include <array>

#include <gtest/gtest.h>

namespace leisure::vulkan_detail {
namespace {

TEST(VulkanSwapchainPolicyTest, SuboptimalPresentStillCountsAsSuccess) {
  EXPECT_TRUE(IsSuccessfulPresentResult(VK_SUCCESS));
  EXPECT_TRUE(IsSuccessfulPresentResult(VK_SUBOPTIMAL_KHR));
  EXPECT_FALSE(IsSuccessfulPresentResult(VK_ERROR_OUT_OF_DATE_KHR));
  EXPECT_FALSE(IsSuccessfulPresentResult(VK_ERROR_DEVICE_LOST));
}

TEST(VulkanSwapchainPolicyTest, ExternalCoverCanDisableOcclusionClipping) {
  EXPECT_EQ(SelectClipped(true), VK_TRUE);
  EXPECT_EQ(SelectClipped(false), VK_FALSE);
}

TEST(VulkanSwapchainPolicyTest, OpaqueModeRequiresExactSupport) {
  const auto selected = SelectCompositeAlpha(
      false, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR |
                 VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR);
  ASSERT_TRUE(selected.has_value());
  EXPECT_EQ(selected->native_mode, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
  EXPECT_FALSE(selected->software_premultiplied_composition);
  EXPECT_FALSE(SelectCompositeAlpha(
      false, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR).has_value());
}

TEST(VulkanSwapchainPolicyTest, TransparentModeNeverFallsBackToOpaque) {
  const auto selected = SelectCompositeAlpha(
      true, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR |
                VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR);
  ASSERT_TRUE(selected.has_value());
  EXPECT_EQ(selected->native_mode,
            VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR);
  EXPECT_FALSE(selected->software_premultiplied_composition);
  EXPECT_FALSE(SelectCompositeAlpha(
      true, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR).has_value());
}

TEST(VulkanSwapchainPolicyTest,
     WindowsSoftwareCompositionRequiresExplicitOptIn) {
  const auto selected = SelectCompositeAlpha(
      true, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, true);
  ASSERT_TRUE(selected.has_value());
  EXPECT_EQ(selected->native_mode, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
  EXPECT_TRUE(selected->software_premultiplied_composition);
}

TEST(VulkanSwapchainPolicyTest,
     WindowsSoftwareCompositionOwnsAlphaCapableWindowLifetime) {
  const auto selected = SelectCompositeAlpha(
      true, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR |
                VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
      true);
  ASSERT_TRUE(selected.has_value());
  EXPECT_EQ(selected->native_mode, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
  EXPECT_TRUE(selected->software_premultiplied_composition);
}

TEST(VulkanSwapchainPolicyTest,
     WindowsSoftwareCompositionStaysActiveForOpaqueFrames) {
  const auto selected = SelectCompositeAlpha(
      false, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, true);
  ASSERT_TRUE(selected.has_value());
  EXPECT_EQ(selected->native_mode, VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
  EXPECT_TRUE(selected->software_premultiplied_composition);
}

TEST(VulkanSwapchainPolicyTest, UnboundedMaximumKeepsRequestedImageCount) {
  EXPECT_EQ(SelectImageCount(3, 2, 0), 3u);
}

TEST(VulkanSwapchainPolicyTest, ImageCountRespectsSurfaceRange) {
  EXPECT_EQ(SelectImageCount(1, 2, 4), 2u);
  EXPECT_EQ(SelectImageCount(6, 2, 4), 4u);
}

TEST(VulkanSwapchainPolicyTest, PrefersBgraSrgbSurfaceFormat) {
  const std::array formats = {
      VkSurfaceFormatKHR{VK_FORMAT_R8G8B8A8_SRGB,
                         VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
      VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_SRGB,
                         VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
  };
  const auto selected = SelectSrgbSurfaceFormat(formats);
  ASSERT_TRUE(selected.has_value());
  EXPECT_EQ(selected->format, VK_FORMAT_B8G8R8A8_SRGB);
}

TEST(VulkanSwapchainPolicyTest, RejectsLinearSurfaceFallback) {
  const std::array formats = {
      VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM,
                         VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
  };
  EXPECT_FALSE(SelectSrgbSurfaceFormat(formats).has_value());
}

TEST(VulkanSwapchainPolicyTest, SynchronizedPresentationAlwaysSelectsFifo) {
  const std::array modes = {
      VK_PRESENT_MODE_IMMEDIATE_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
      VK_PRESENT_MODE_FIFO_KHR,
  };
  EXPECT_EQ(SelectPresentMode(PresentationPolicy::Synchronized, modes),
            VK_PRESENT_MODE_FIFO_KHR);
}

TEST(VulkanSwapchainPolicyTest, LowLatencyNoTearingPrefersMailbox) {
  const std::array modes = {
      VK_PRESENT_MODE_FIFO_KHR,
      VK_PRESENT_MODE_IMMEDIATE_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
  };
  EXPECT_EQ(
      SelectPresentMode(PresentationPolicy::LowLatencyNoTearing, modes),
      VK_PRESENT_MODE_MAILBOX_KHR);
}

TEST(VulkanSwapchainPolicyTest, LowLatencyNoTearingFallsBackToFifo) {
  const std::array modes = {
      VK_PRESENT_MODE_FIFO_KHR,
      VK_PRESENT_MODE_IMMEDIATE_KHR,
  };
  EXPECT_EQ(
      SelectPresentMode(PresentationPolicy::LowLatencyNoTearing, modes),
      VK_PRESENT_MODE_FIFO_KHR);
}

TEST(VulkanSwapchainPolicyTest, UncappedAllowTearingPrefersImmediate) {
  const std::array modes = {
      VK_PRESENT_MODE_FIFO_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
      VK_PRESENT_MODE_IMMEDIATE_KHR,
  };
  EXPECT_EQ(SelectPresentMode(
                PresentationPolicy::UncappedAllowTearing, modes),
            VK_PRESENT_MODE_IMMEDIATE_KHR);
}

TEST(VulkanSwapchainPolicyTest, UncappedAllowTearingFallsBackToMailbox) {
  const std::array modes = {
      VK_PRESENT_MODE_FIFO_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
  };
  EXPECT_EQ(SelectPresentMode(
                PresentationPolicy::UncappedAllowTearing, modes),
            VK_PRESENT_MODE_MAILBOX_KHR);
}

TEST(VulkanSwapchainPolicyTest, FifoIsTheRequiredFinalFallback) {
  const std::array modes = {VK_PRESENT_MODE_FIFO_KHR};
  EXPECT_EQ(SelectPresentMode(
                PresentationPolicy::UncappedAllowTearing, modes),
            VK_PRESENT_MODE_FIFO_KHR);
}

}  // namespace
}  // namespace leisure::vulkan_detail
