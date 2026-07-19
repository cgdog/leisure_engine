#pragma once

#include <optional>
#include <span>

#include <vulkan/vulkan.h>

#include <leisure/rhi/rhi_swapchain.h>

namespace leisure::vulkan_detail {

/** Selects the sRGB surface format required by the presentation contract. */
inline std::optional<VkSurfaceFormatKHR> SelectSrgbSurfaceFormat(
    std::span<const VkSurfaceFormatKHR> supported_formats) {
  constexpr VkFormat kPreferredFormats[] = {
      VK_FORMAT_B8G8R8A8_SRGB,
      VK_FORMAT_R8G8B8A8_SRGB,
  };
  for (VkFormat preferred : kPreferredFormats) {
    for (const VkSurfaceFormatKHR& candidate : supported_formats) {
      if (candidate.format == preferred &&
          candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
        return candidate;
      }
    }
  }
  return std::nullopt;
}

/** Selects the native present mode for a product-level presentation goal. */
inline VkPresentModeKHR SelectPresentMode(
    PresentationPolicy policy,
    std::span<const VkPresentModeKHR> supported_modes) {
  if (policy == PresentationPolicy::Synchronized) {
    return VK_PRESENT_MODE_FIFO_KHR;
  }

  if (policy == PresentationPolicy::LowLatencyNoTearing) {
    for (VkPresentModeKHR mode : supported_modes) {
      if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
        return mode;
      }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
  }

  for (VkPresentModeKHR mode : supported_modes) {
    if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) {
      return mode;
    }
  }
  for (VkPresentModeKHR mode : supported_modes) {
    if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
      return mode;
    }
  }
  return VK_PRESENT_MODE_FIFO_KHR;
}

}  // namespace leisure::vulkan_detail
