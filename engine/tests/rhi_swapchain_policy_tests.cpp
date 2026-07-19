#include "rhi/backend/vulkan/vulkan_swapchain_policy.h"

#include <array>

#include <gtest/gtest.h>

namespace leisure::vulkan_detail {
namespace {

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

TEST(VulkanSwapchainPolicyTest, VsyncAlwaysSelectsFifo) {
  const std::array modes = {
      VK_PRESENT_MODE_IMMEDIATE_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
      VK_PRESENT_MODE_FIFO_KHR,
  };
  EXPECT_EQ(SelectPresentMode(true, modes), VK_PRESENT_MODE_FIFO_KHR);
}

TEST(VulkanSwapchainPolicyTest, UncappedPresentationPrefersImmediate) {
  const std::array modes = {
      VK_PRESENT_MODE_FIFO_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
      VK_PRESENT_MODE_IMMEDIATE_KHR,
  };
  EXPECT_EQ(SelectPresentMode(false, modes),
            VK_PRESENT_MODE_IMMEDIATE_KHR);
}

TEST(VulkanSwapchainPolicyTest, UncappedPresentationFallsBackToMailbox) {
  const std::array modes = {
      VK_PRESENT_MODE_FIFO_KHR,
      VK_PRESENT_MODE_MAILBOX_KHR,
  };
  EXPECT_EQ(SelectPresentMode(false, modes), VK_PRESENT_MODE_MAILBOX_KHR);
}

TEST(VulkanSwapchainPolicyTest, FifoIsTheRequiredFinalFallback) {
  const std::array modes = {VK_PRESENT_MODE_FIFO_KHR};
  EXPECT_EQ(SelectPresentMode(false, modes), VK_PRESENT_MODE_FIFO_KHR);
}

}  // namespace
}  // namespace leisure::vulkan_detail
