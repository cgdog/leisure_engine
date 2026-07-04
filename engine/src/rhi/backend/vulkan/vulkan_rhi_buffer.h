#pragma once

#include "leisure/rhi/rhi_buffer.h"
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Vulkan-based buffer implementation.
     */
    class VulkanRHIBuffer : public IRHIBuffer {
    public:
        /**
         * @brief Constructs a Vulkan buffer.
         * 
         * @param device RHI device for resource creation.
         * @param size Buffer size in bytes.
         * @param usage Buffer usage flags.
         * @param data Initial data (can be nullptr).
         */
        VulkanRHIBuffer(IRHIDevice* device, size_t size, RHIBufferUsage usage, const void* data);

        /**
         * @brief Destroys the buffer.
         */
        ~VulkanRHIBuffer() override;

        /**
         * @brief Gets the buffer size.
         */
        size_t GetSize() const override { return size_; }

        bool UpdateData(const void* data, size_t size, size_t offset = 0) override;
        bool ReadData(void* out_data, size_t size,
                      size_t offset = 0) const override;

        bool IsValid() const override { return buffer_ != VK_NULL_HANDLE; }

        VkBuffer NativeBuffer() const { return buffer_; }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VmaAllocator allocator_ = VK_NULL_HANDLE;
        VkBuffer buffer_ = VK_NULL_HANDLE;
        VmaAllocation allocation_ = VK_NULL_HANDLE;
        size_t size_ = 0;
    };
}
