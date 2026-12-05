#pragma once

#include <vulkan/vulkan.h>

namespace leisure::vulkan_detail {

inline void RecordSwapchainReadback(VkCommandBuffer command_buffer,
                                    VkImage image, VkBuffer staging_buffer,
                                    uint32_t width, uint32_t height) {
  VkImageMemoryBarrier to_transfer{};
  to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  to_transfer.srcAccessMask = 0;
  to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  to_transfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_transfer.image = image;
  to_transfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  to_transfer.subresourceRange.baseMipLevel = 0;
  to_transfer.subresourceRange.levelCount = 1;
  to_transfer.subresourceRange.baseArrayLayer = 0;
  to_transfer.subresourceRange.layerCount = 1;

  vkCmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                       nullptr, 1, &to_transfer);

  VkBufferImageCopy region{};
  region.bufferOffset = 0;
  region.bufferRowLength = 0;
  region.bufferImageHeight = 0;
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.mipLevel = 0;
  region.imageSubresource.baseArrayLayer = 0;
  region.imageSubresource.layerCount = 1;
  region.imageOffset = {0, 0, 0};
  region.imageExtent = {width, height, 1};

  vkCmdCopyImageToBuffer(command_buffer, image,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging_buffer,
                         1, &region);

  VkImageMemoryBarrier to_present = to_transfer;
  to_present.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  to_present.dstAccessMask = 0;
  to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

  VkBufferMemoryBarrier to_host{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
  to_host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  to_host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  to_host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_host.buffer = staging_buffer;
  to_host.size = VK_WHOLE_SIZE;
  vkCmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                       VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT |
                           VK_PIPELINE_STAGE_HOST_BIT,
                       0, 0, nullptr, 1, &to_host, 1, &to_present);
}

} // namespace leisure::vulkan_detail

#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
#include <array>
#include <span>
#include <vector>
#include <vk_mem_alloc.h>

namespace leisure::vulkan_detail {
// Two persistent host-visible transfer buffers let the compositor consume a
// completed frame without waiting on the current graphics submission. WSI
// completion semaphores follow image ownership, independent of these slots.
class WindowsAlphaReadbackQueue {
public:
  WindowsAlphaReadbackQueue() = default;
  ~WindowsAlphaReadbackQueue() { Release(); }
  WindowsAlphaReadbackQueue(const WindowsAlphaReadbackQueue &) = delete;
  WindowsAlphaReadbackQueue &
  operator=(const WindowsAlphaReadbackQueue &) = delete;
  struct Slot {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    void *mapped = nullptr;
    VkFence copied = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
  };
  bool Ensure(VkDevice device, VkQueue queue, VmaAllocator allocator,
              VkCommandPool pool, VkExtent2D extent, size_t image_count) {
    if (device_ != VK_NULL_HANDLE)
      return true;
    device_ = device;
    queue_ = queue;
    allocator_ = allocator;
    pool_ = pool;
    extent_ = extent;
    bytes_ = static_cast<VkDeviceSize>(extent.width) * extent.height * 4;
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer.size = bytes_;
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    alloc.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
                  VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkCommandBufferAllocateInfo cmd{
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cmd.commandPool = pool_;
    cmd.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cmd.commandBufferCount = 1;
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (Slot &slot : slots_) {
      VmaAllocationInfo info{};
      if (vmaCreateBuffer(allocator_, &buffer, &alloc, &slot.buffer,
                          &slot.allocation, &info) != VK_SUCCESS ||
          !info.pMappedData ||
          vkAllocateCommandBuffers(device_, &cmd, &slot.command) !=
              VK_SUCCESS ||
          vkCreateFence(device_, &fence, nullptr, &slot.copied) != VK_SUCCESS) {
        Release();
        return false;
      }
      slot.mapped = info.pMappedData;
    }
    finished_.resize(image_count, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (VkSemaphore &signal : finished_) {
      if (vkCreateSemaphore(device_, &semaphore, nullptr, &signal) !=
          VK_SUCCESS) {
        Release();
        return false;
      }
    }
    return true;
  }
  void Release() {
    if (device_ == VK_NULL_HANDLE)
      return;
    (void)vkQueueWaitIdle(queue_);
    for (Slot &slot : slots_) {
      if (slot.command)
        vkFreeCommandBuffers(device_, pool_, 1, &slot.command);
      if (slot.buffer)
        vmaDestroyBuffer(allocator_, slot.buffer, slot.allocation);
      if (slot.copied)
        vkDestroyFence(device_, slot.copied, nullptr);
      slot = {};
    }
    for (VkSemaphore sem : finished_) {
      if (sem)
        vkDestroySemaphore(device_, sem, nullptr);
    }
    finished_.clear();
    published_ = 0;
    submitted_ = 0;
    next_ = 0;
    device_ = VK_NULL_HANDLE;
  }
  bool Submit(uint32_t image_index, VkImage image, VkSemaphore render_finished,
              VkSemaphore *ready_for_present) {
    if (image_index >= finished_.size())
      return false;
    Slot &slot = slots_[next_];
    if (vkWaitForFences(device_, 1, &slot.copied, VK_TRUE, UINT64_MAX) !=
            VK_SUCCESS ||
        vkResetCommandBuffer(slot.command, 0) != VK_SUCCESS)
      return false;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(slot.command, &begin) != VK_SUCCESS)
      return false;
    RecordSwapchainReadback(slot.command, image, slot.buffer, extent_.width,
                            extent_.height);
    if (vkEndCommandBuffer(slot.command) != VK_SUCCESS ||
        vkResetFences(device_, 1, &slot.copied) != VK_SUCCESS)
      return false;
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    if (render_finished) {
      submit.waitSemaphoreCount = 1;
      submit.pWaitSemaphores = &render_finished;
      submit.pWaitDstStageMask = &stage;
    }
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &slot.command;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &finished_[image_index];
    if (vkQueueSubmit(queue_, 1, &submit, slot.copied) != VK_SUCCESS)
      return false;
    *ready_for_present = finished_[image_index];
    return true;
  }
  // The first image, first-present reveal, screenshots, and resumed frames
  // must have reached DirectComposition when the caller returns. Regular
  // frames may display the previous submitted copy while this one renders.
  template <typename Publish>
  bool PublishReady(bool allow_deferred, Publish publish) {
    const size_t current = next_;
    const uint64_t frame = ++submitted_;
    size_t index = current;
    uint64_t sequence = frame;
    if (allow_deferred && frame > 1) {
      const VkResult status = vkGetFenceStatus(device_, slots_[current].copied);
      if (status == VK_NOT_READY) {
        index = 1 - current;
        sequence = frame - 1;
      } else if (status != VK_SUCCESS) {
        return false;
      }
    }
    next_ = 1 - current;
    // The previous copy might already have been published synchronously.
    if (sequence == published_)
      return true;
    Slot &slot = slots_[index];
    if (vkWaitForFences(device_, 1, &slot.copied, VK_TRUE, UINT64_MAX) !=
            VK_SUCCESS ||
        vmaInvalidateAllocation(allocator_, slot.allocation, 0, bytes_) !=
            VK_SUCCESS) {
      return false;
    }
    const auto *pixels = static_cast<const uint8_t *>(slot.mapped);
    if (!publish(std::span<const uint8_t>(pixels, static_cast<size_t>(bytes_))))
      return false;
    published_ = sequence;
    return true;
  }

private:
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  VmaAllocator allocator_ = VK_NULL_HANDLE;
  VkCommandPool pool_ = VK_NULL_HANDLE;
  VkExtent2D extent_{};
  VkDeviceSize bytes_ = 0;
  std::array<Slot, 2> slots_{};
  std::vector<VkSemaphore> finished_;
  uint64_t submitted_ = 0;
  uint64_t published_ = 0;
  size_t next_ = 0;
};

} // namespace leisure::vulkan_detail
#endif
