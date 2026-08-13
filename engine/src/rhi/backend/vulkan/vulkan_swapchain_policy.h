#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

#include <vulkan/vulkan.h>

#include <leisure/rhi/rhi_swapchain.h>

namespace leisure::vulkan_detail {

/** VK_SUBOPTIMAL_KHR still means the image was successfully presented. */
inline bool IsSuccessfulPresentResult(VkResult result) {
  return result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
}

/** Maps the backend-neutral occlusion policy to VkSwapchainCreateInfoKHR. */
inline VkBool32 SelectClipped(bool allow_present_clipping) {
  return allow_present_clipping ? VK_TRUE : VK_FALSE;
}

/** Selects the exact native composite-alpha mode; no opaque fallback. */
inline std::optional<VkCompositeAlphaFlagBitsKHR> SelectCompositeAlpha(
    bool transparent, VkCompositeAlphaFlagsKHR supported_modes) {
  const VkCompositeAlphaFlagBitsKHR requested = transparent
      ? VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR
      : VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  if ((supported_modes & requested) == 0) {
    return std::nullopt;
  }
  return requested;
}

/** Chooses a legal swapchain image count; max=0 means no implementation cap. */
inline uint32_t SelectImageCount(uint32_t requested, uint32_t minimum,
                                 uint32_t maximum) {
  const uint32_t lower_bound = std::max(1u, minimum);
  const uint32_t requested_count = std::max(requested, lower_bound);
  return maximum == 0 ? requested_count
                      : std::clamp(requested_count, lower_bound, maximum);
}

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
