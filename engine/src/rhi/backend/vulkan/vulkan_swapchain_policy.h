#pragma once

#include <optional>
#include <span>

#include <vulkan/vulkan.h>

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

/** Selects the native present mode that implements EngineConfig::vsync. */
inline VkPresentModeKHR SelectPresentMode(
    bool vsync, std::span<const VkPresentModeKHR> supported_modes) {
  // FIFO is guaranteed by Vulkan and is the only mode whose pacing contract
  // matches swap-interval-one presentation on D3D12 and display sync on Metal.
  if (vsync) {
    return VK_PRESENT_MODE_FIFO_KHR;
  }

  for (VkPresentModeKHR mode : supported_modes) {
    if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) {
      return mode;
    }
  }
  // MAILBOX remains an uncapped, tear-free fallback when immediate present is
  // unavailable. FIFO is the specification-mandated final fallback.
  for (VkPresentModeKHR mode : supported_modes) {
    if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
      return mode;
    }
  }
  return VK_PRESENT_MODE_FIFO_KHR;
}

}  // namespace leisure::vulkan_detail
