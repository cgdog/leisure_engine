#pragma once

#include <cstdint>
#include <span>

#include <memory>

namespace leisure::vulkan_detail {

/**
 * Presents premultiplied Vulkan readback pixels through DirectComposition.
 *
 * Windows Vulkan WSI implementations may expose only OPAQUE composite alpha.
 * This private bridge keeps the Vulkan renderer and swapchain active while a
 * DirectComposition visual owns the HWND client presentation.
 */
class WindowsVulkanAlphaCompositor {
 public:
  explicit WindowsVulkanAlphaCompositor(void* native_window);
  ~WindowsVulkanAlphaCompositor();

  WindowsVulkanAlphaCompositor(const WindowsVulkanAlphaCompositor&) = delete;
  WindowsVulkanAlphaCompositor& operator=(
      const WindowsVulkanAlphaCompositor&) = delete;

  /** Arms the HWND composition target before the window becomes visible. */
  bool Prepare(uint32_t width, uint32_t height);

  /** Uploads one premultiplied BGRA8 or RGBA8 frame to DirectComposition. */
  bool Present(uint32_t width, uint32_t height, std::span<const uint8_t> pixels,
               bool source_bgra);

  /** Replace any queued ordinary frame with these independently owned pixels. */
  bool QueuePresent(uint32_t width, uint32_t height,
                    std::span<const uint8_t> pixels, bool source_bgra);

  /** Propagates a native upload failure even when there is no new image. */
  bool IsOperational() const;

  /** Detaches the main-window visual during compositor shutdown. */
  bool Disable();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace leisure::vulkan_detail
