#include "vulkan_rhi_buffer.h"
#include "vulkan_rhi_device.h"
#include <leisure/core/logger.h>
#include <cstring>

namespace leisure {
    VulkanRHIBuffer::VulkanRHIBuffer(IRHIDevice* device, size_t size, RHIBufferUsage usage, const void* data)
        : size_(size) {
        
        logical_device_ = static_cast<VulkanRHIDevice*>(device)->NativeDevice();
        allocator_ = static_cast<VulkanRHIDevice*>(device)->NativeVmaAllocator();
        
        // Convert RHI usage to Vulkan usage
        VkBufferUsageFlags vk_usage = 0;
        uint32_t usage_bits = static_cast<uint32_t>(usage);
        
        if (usage_bits & static_cast<uint32_t>(RHIBufferUsage::Vertex)) {
            vk_usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        }
        if (usage_bits & static_cast<uint32_t>(RHIBufferUsage::Index)) {
            vk_usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        }
        if (usage_bits & static_cast<uint32_t>(RHIBufferUsage::Uniform)) {
            vk_usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        }
        if (usage_bits & static_cast<uint32_t>(RHIBufferUsage::Storage)) {
            vk_usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        }
        
        // Create buffer with VMA
        VkBufferCreateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer_info.size = size;
        buffer_info.usage = vk_usage;
        buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        
        VmaAllocationCreateInfo alloc_info{};
        alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        
        if (vmaCreateBuffer(allocator_, &buffer_info, &alloc_info, &buffer_, &allocation_, nullptr) != VK_SUCCESS) {
            LOG_ERROR("Failed to create Vulkan buffer");
            buffer_ = VK_NULL_HANDLE;
            allocation_ = VK_NULL_HANDLE;
            return;
        }
        
        if (data && !UpdateData(data, size)) {
            LOG_WARN("Failed to upload initial buffer data");
        }
    }

    VulkanRHIBuffer::~VulkanRHIBuffer() {
        if (buffer_ != VK_NULL_HANDLE && allocator_ != VK_NULL_HANDLE) {
            vmaDestroyBuffer(allocator_, buffer_, allocation_);
            buffer_ = VK_NULL_HANDLE;
            allocation_ = VK_NULL_HANDLE;
        }
    }

    bool VulkanRHIBuffer::UpdateData(const void* data, size_t size, size_t offset) {
        if (!data || buffer_ == VK_NULL_HANDLE || allocation_ == VK_NULL_HANDLE) {
            return false;
        }
        if (offset > size_ || size > size_ - offset) {
            LOG_ERROR("Buffer update out of range: offset={}, size={}, buffer={}", offset, size, size_);
            return false;
        }

        void* mapped_data = nullptr;
        if (vmaMapMemory(allocator_, allocation_, &mapped_data) != VK_SUCCESS) {
            LOG_WARN("Failed to map buffer for data upload");
            return false;
        }

        std::memcpy(static_cast<uint8_t*>(mapped_data) + offset, data, size);
        vmaFlushAllocation(
            allocator_, allocation_, static_cast<VkDeviceSize>(offset),
            static_cast<VkDeviceSize>(size));
        vmaUnmapMemory(allocator_, allocation_);
        return true;
    }

    bool VulkanRHIBuffer::ReadData(void* out_data, size_t size,
                                   size_t offset) const {
        if (!out_data || buffer_ == VK_NULL_HANDLE ||
            allocation_ == VK_NULL_HANDLE) {
            return false;
        }
        if (offset > size_ || size > size_ - offset) {
            LOG_ERROR("Buffer read out of range: offset={}, size={}, buffer={}",
                      offset, size, size_);
            return false;
        }

        if (vmaInvalidateAllocation(
                allocator_, allocation_, static_cast<VkDeviceSize>(offset),
                static_cast<VkDeviceSize>(size)) != VK_SUCCESS) {
            LOG_WARN("Failed to invalidate buffer allocation for readback");
            return false;
        }

        void* mapped_data = nullptr;
        if (vmaMapMemory(allocator_, allocation_, &mapped_data) != VK_SUCCESS) {
            LOG_WARN("Failed to map buffer for readback");
            return false;
        }

        std::memcpy(out_data, static_cast<const uint8_t*>(mapped_data) + offset,
                    size);
        vmaUnmapMemory(allocator_, allocation_);
        return true;
    }
}
