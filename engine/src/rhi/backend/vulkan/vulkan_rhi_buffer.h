#pragma once

#include "leisure/rhi/rhi_buffer.h"
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Vulkan-based buffer implementation.
     */
    class VulkanRHIBuffer
        : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHIBuffer,
                                  IRHIBuffer> {
    public:
        /**
         * @brief Constructs a Vulkan buffer.
         * 
         * @param device RHI device for resource creation.
         * @param desc Complete buffer creation description.
         */
        VulkanRHIBuffer(IRHIDevice* device, const RHIBufferDesc& desc);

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
        bool CopyFromHost(const void* data, size_t size, size_t offset);
        bool CopyToHost(void* out_data, size_t size, size_t offset) const;
        bool SubmitCopy(VkBuffer source, VkBuffer destination, size_t size,
                        size_t source_offset, size_t destination_offset) const;

        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkQueue graphics_queue_ = VK_NULL_HANDLE;
        VkCommandPool command_pool_ = VK_NULL_HANDLE;
        VmaAllocator allocator_ = VK_NULL_HANDLE;
        VkBuffer buffer_ = VK_NULL_HANDLE;
        VmaAllocation allocation_ = VK_NULL_HANDLE;
        size_t size_ = 0;
        RHIMemoryClass memory_class_ = RHIMemoryClass::GpuOnly;
    };
}
