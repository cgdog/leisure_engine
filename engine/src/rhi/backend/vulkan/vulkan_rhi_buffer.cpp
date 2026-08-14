#include "vulkan_rhi_buffer.h"

#include "vulkan_rhi_device.h"
#include "vulkan_rhi_object.h"

#include <leisure/core/logger.h>

#include <cstring>

namespace leisure {
namespace {

VkBufferUsageFlags ToVkBufferUsage(RHIBufferUsage usage) {
    const uint32_t bits = static_cast<uint32_t>(usage);
    VkBufferUsageFlags result = 0;
    if (bits & static_cast<uint32_t>(RHIBufferUsage::Vertex)) {
        result |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    }
    if (bits & static_cast<uint32_t>(RHIBufferUsage::Index)) {
        result |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    }
    if (bits & static_cast<uint32_t>(RHIBufferUsage::Uniform)) {
        result |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    }
    if (bits & static_cast<uint32_t>(RHIBufferUsage::Storage)) {
        result |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    }
    if (bits & static_cast<uint32_t>(RHIBufferUsage::Indirect)) {
        result |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    }
    if (bits & static_cast<uint32_t>(RHIBufferUsage::CopySource)) {
        result |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    }
    if (bits & static_cast<uint32_t>(RHIBufferUsage::CopyDestination)) {
        result |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    }
    return result;
}

bool ValidateRange(size_t buffer_size, size_t size, size_t offset,
                   [[maybe_unused]] const char* operation) {
    if (offset <= buffer_size && size <= buffer_size - offset) {
        return true;
    }
    LOG_ERROR("Buffer {} out of range: offset={}, size={}, buffer={}",
              operation, offset, size, buffer_size);
    return false;
}

}  // namespace

VulkanRHIBuffer::VulkanRHIBuffer(IRHIDevice* device,
                                 const RHIBufferDesc& desc)
    : size_(desc.size), memory_class_(desc.memory_class) {
    auto* vulkan_device = AsVulkan<VulkanRHIDevice>(device);
    if (!vulkan_device || desc.size == 0) {
        LOG_ERROR("Cannot create Vulkan buffer with an invalid device or size");
        return;
    }

    logical_device_ = vulkan_device->NativeDevice();
    graphics_queue_ = vulkan_device->NativeGraphicsQueue();
    command_pool_ = vulkan_device->NativeCommandPool();
    allocator_ = vulkan_device->NativeVmaAllocator();

    VkBufferUsageFlags vk_usage = ToVkBufferUsage(desc.usage);
    if (memory_class_ == RHIMemoryClass::GpuOnly) {
        vk_usage |= VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                    VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    }

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = static_cast<VkDeviceSize>(desc.size);
    buffer_info.usage = vk_usage;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    switch (memory_class_) {
        case RHIMemoryClass::GpuOnly:
            allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
            break;
        case RHIMemoryClass::CpuToGpu:
            allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            allocation_info.flags =
                VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
            break;
        case RHIMemoryClass::GpuToCpu:
            allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            allocation_info.flags =
                VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
            break;
    }

    if (vmaCreateBuffer(allocator_, &buffer_info, &allocation_info, &buffer_,
                        &allocation_, nullptr) != VK_SUCCESS) {
        LOG_ERROR("Failed to create Vulkan buffer '{}', size={}",
                  desc.debug_name, desc.size);
        buffer_ = VK_NULL_HANDLE;
        allocation_ = VK_NULL_HANDLE;
        return;
    }

    if (desc.initial_data) {
        const size_t initial_size =
            desc.initial_data_size == 0 ? desc.size : desc.initial_data_size;
        if (initial_size > desc.size ||
            !UpdateData(desc.initial_data, initial_size)) {
            LOG_ERROR("Failed to upload initial data for Vulkan buffer '{}'",
                      desc.debug_name);
            vmaDestroyBuffer(allocator_, buffer_, allocation_);
            buffer_ = VK_NULL_HANDLE;
            allocation_ = VK_NULL_HANDLE;
        }
    }
}

VulkanRHIBuffer::~VulkanRHIBuffer() {
    if (buffer_ != VK_NULL_HANDLE && allocator_ != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, buffer_, allocation_);
    }
}

bool VulkanRHIBuffer::UpdateData(const void* data, size_t size,
                                 size_t offset) {
    if (!data || buffer_ == VK_NULL_HANDLE || allocation_ == VK_NULL_HANDLE ||
        !ValidateRange(size_, size, offset, "update")) {
        return false;
    }
    if (memory_class_ == RHIMemoryClass::GpuOnly) {
        return CopyFromHost(data, size, offset);
    }

    void* mapped_data = nullptr;
    if (vmaMapMemory(allocator_, allocation_, &mapped_data) != VK_SUCCESS) {
        LOG_ERROR("Failed to map Vulkan buffer for upload");
        return false;
    }
    std::memcpy(static_cast<uint8_t*>(mapped_data) + offset, data, size);
    const VkResult flush_result = vmaFlushAllocation(
        allocator_, allocation_, static_cast<VkDeviceSize>(offset),
        static_cast<VkDeviceSize>(size));
    vmaUnmapMemory(allocator_, allocation_);
    return flush_result == VK_SUCCESS;
}

bool VulkanRHIBuffer::ReadData(void* out_data, size_t size,
                               size_t offset) const {
    if (!out_data || buffer_ == VK_NULL_HANDLE ||
        allocation_ == VK_NULL_HANDLE ||
        !ValidateRange(size_, size, offset, "read")) {
        return false;
    }
    if (memory_class_ == RHIMemoryClass::GpuOnly) {
        return CopyToHost(out_data, size, offset);
    }

    if (vmaInvalidateAllocation(
            allocator_, allocation_, static_cast<VkDeviceSize>(offset),
            static_cast<VkDeviceSize>(size)) != VK_SUCCESS) {
        LOG_ERROR("Failed to invalidate Vulkan buffer for readback");
        return false;
    }
    void* mapped_data = nullptr;
    if (vmaMapMemory(allocator_, allocation_, &mapped_data) != VK_SUCCESS) {
        LOG_ERROR("Failed to map Vulkan buffer for readback");
        return false;
    }
    std::memcpy(out_data,
                static_cast<const uint8_t*>(mapped_data) + offset, size);
    vmaUnmapMemory(allocator_, allocation_);
    return true;
}

bool VulkanRHIBuffer::CopyFromHost(const void* data, size_t size,
                                   size_t offset) {
    VkBufferCreateInfo staging_info{};
    staging_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    staging_info.size = static_cast<VkDeviceSize>(size);
    staging_info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    staging_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    allocation_info.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;

    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    if (vmaCreateBuffer(allocator_, &staging_info, &allocation_info, &staging,
                        &staging_allocation, nullptr) != VK_SUCCESS) {
        return false;
    }

    void* mapped = nullptr;
    bool ok = vmaMapMemory(allocator_, staging_allocation, &mapped) == VK_SUCCESS;
    if (ok) {
        std::memcpy(mapped, data, size);
        ok = vmaFlushAllocation(allocator_, staging_allocation, 0,
                                static_cast<VkDeviceSize>(size)) == VK_SUCCESS;
        vmaUnmapMemory(allocator_, staging_allocation);
    }
    if (ok) {
        ok = SubmitCopy(staging, buffer_, size, 0, offset);
    }
    vmaDestroyBuffer(allocator_, staging, staging_allocation);
    return ok;
}

bool VulkanRHIBuffer::CopyToHost(void* out_data, size_t size,
                                 size_t offset) const {
    VkBufferCreateInfo staging_info{};
    staging_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    staging_info.size = static_cast<VkDeviceSize>(size);
    staging_info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    staging_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;

    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    if (vmaCreateBuffer(allocator_, &staging_info, &allocation_info, &staging,
                        &staging_allocation, nullptr) != VK_SUCCESS) {
        return false;
    }

    bool ok = SubmitCopy(buffer_, staging, size, offset, 0);
    if (ok) {
        ok = vmaInvalidateAllocation(
                 allocator_, staging_allocation, 0,
                 static_cast<VkDeviceSize>(size)) == VK_SUCCESS;
    }
    void* mapped = nullptr;
    if (ok) {
        ok = vmaMapMemory(allocator_, staging_allocation, &mapped) == VK_SUCCESS;
    }
    if (ok) {
        std::memcpy(out_data, mapped, size);
        vmaUnmapMemory(allocator_, staging_allocation);
    }
    vmaDestroyBuffer(allocator_, staging, staging_allocation);
    return ok;
}

bool VulkanRHIBuffer::SubmitCopy(VkBuffer source, VkBuffer destination,
                                 size_t size, size_t source_offset,
                                 size_t destination_offset) const {
    VkCommandBufferAllocateInfo allocate_info{};
    allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocate_info.commandPool = command_pool_;
    allocate_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate_info.commandBufferCount = 1;

    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(logical_device_, &allocate_info,
                                 &command_buffer) != VK_SUCCESS) {
        return false;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    bool ok = vkBeginCommandBuffer(command_buffer, &begin_info) == VK_SUCCESS;
    if (ok) {
        VkBufferCopy copy{};
        copy.srcOffset = static_cast<VkDeviceSize>(source_offset);
        copy.dstOffset = static_cast<VkDeviceSize>(destination_offset);
        copy.size = static_cast<VkDeviceSize>(size);
        vkCmdCopyBuffer(command_buffer, source, destination, 1, &copy);
        ok = vkEndCommandBuffer(command_buffer) == VK_SUCCESS;
    }

    VkFence fence = VK_NULL_HANDLE;
    if (ok) {
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        ok = vkCreateFence(logical_device_, &fence_info, nullptr, &fence) ==
             VK_SUCCESS;
    }
    if (ok) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &command_buffer;
        ok = vkQueueSubmit(graphics_queue_, 1, &submit_info, fence) ==
             VK_SUCCESS;
    }
    if (ok) {
        ok = vkWaitForFences(logical_device_, 1, &fence, VK_TRUE,
                             UINT64_MAX) == VK_SUCCESS;
    }
    if (fence != VK_NULL_HANDLE) {
        vkDestroyFence(logical_device_, fence, nullptr);
    }
    vkFreeCommandBuffers(logical_device_, command_pool_, 1, &command_buffer);
    return ok;
}

}  // namespace leisure
