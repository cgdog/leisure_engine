#include "vulkan_rhi_buffer.h"
#include "vulkan_rhi_device.h"
#include <spdlog/spdlog.h>
#include <cstring>

namespace leisure {
    VulkanRHIBuffer::VulkanRHIBuffer(IRHIDevice* device, size_t size, RHIBufferUsage usage, const void* data)
        : size_(size) {
        
        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());
        allocator_ = static_cast<VmaAllocator>(device->GetVmaAllocator());
        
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
            SPDLOG_ERROR("Failed to create Vulkan buffer");
            buffer_ = VK_NULL_HANDLE;
            allocation_ = VK_NULL_HANDLE;
            return;
        }
        
        // Upload initial data if provided
        if (data) {
            void* mapped_data;
            if (vmaMapMemory(allocator_, allocation_, &mapped_data) == VK_SUCCESS) {
                std::memcpy(mapped_data, data, size);
                vmaUnmapMemory(allocator_, allocation_);
            } else {
                SPDLOG_WARN("Failed to map buffer for initial data upload");
            }
        }
    }

    VulkanRHIBuffer::~VulkanRHIBuffer() {
        if (buffer_ != VK_NULL_HANDLE && allocator_ != VK_NULL_HANDLE) {
            vmaDestroyBuffer(allocator_, buffer_, allocation_);
            buffer_ = VK_NULL_HANDLE;
            allocation_ = VK_NULL_HANDLE;
        }
    }
}
