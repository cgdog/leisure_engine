#pragma once

#include "leisure/rhi/rhi_device.h"
#include <memory>
#include <mutex>
#include <vulkan/vulkan.h>

// Forward declaration for VMA
struct VmaAllocator_T;
typedef struct VmaAllocator_T* VmaAllocator;

namespace leisure {
    class VulkanRHICommandQueue;
    /**
     * @brief Vulkan-based RHI device implementation.
     * 
     * Implements IRHIDevice interface using Vulkan API.
     * Supports Dynamic Rendering and modern Vulkan features.
     * Integrates VMA (Vulkan Memory Allocator) for efficient memory management.
     */
    class VulkanRHIDevice : public IRHIDevice {
    public:
        /**
         * @brief Constructs a VulkanRHIDevice object.
         * 
         * @param config Device configuration parameters.
         */
        explicit VulkanRHIDevice(const RHIDeviceConfig& config);

        /**
         * @brief Destroys the VulkanRHIDevice object and cleans up resources.
         */
        ~VulkanRHIDevice() override;

        /**
         * @brief Initializes the Vulkan instance and device.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize() override;
        RHIBackend GetBackend() const noexcept override {
            return RHIBackend::Vulkan;
        }
        TypeToken GetImplementationType() const noexcept override {
            return GetRHIImplementationType<VulkanRHIDevice>();
        }

        /**
         * @brief Waits for all GPU operations to complete.
         */
        void WaitIdle() override;

        /**
         * @brief Gets the name of the selected physical device.
         * 
         * @return std::string device name.
         */
        std::string GetDeviceName() const override;

        IRHICommandQueue* GetQueue(RHIQueueType type) const override;
        std::unique_ptr<IRHITimelineFence>
        CreateTimelineFence(uint64_t initial_value = 0) override;
        bool SupportsTextureFormat(RHIFormat format) const override;
        RHITextureFormatFeatureFlags GetTextureFormatFeatures(
            RHIFormat format) const override;
        RHIBackendCapabilities GetCapabilities() const override;
        RHIMemorySnapshot GetMemorySnapshot() const override;

        /**
         * @brief Creates a new Vulkan command buffer.
         * 
         * @return std::unique_ptr<IRHICommandBuffer> New command buffer instance.
         */
        std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
            const RHICommandBufferDesc& desc = {}) override;
        std::unique_ptr<IRHITimestampQueryPool>
        CreateTimestampQueryPool(uint32_t query_count) override;

        VkInstance NativeInstance() const;
        VkDevice NativeDevice() const;
        VkQueue NativeGraphicsQueue() const;
        uint32_t NativeGraphicsQueueFamilyIndex() const;
        VkPhysicalDevice NativePhysicalDevice() const;
        VkCommandPool NativeCommandPool() const;
        VmaAllocator NativeVmaAllocator() const;
        VkResult SubmitGraphics(const VkSubmitInfo& submit_info,
                                VkFence fence = VK_NULL_HANDLE);
        VkResult SubmitGraphics(const VkSubmitInfo2& submit_info,
                                VkFence fence = VK_NULL_HANDLE);
        VkResult WaitGraphicsQueueIdle();

    private:

        class Impl;
        std::unique_ptr<Impl> impl_;
        std::unique_ptr<VulkanRHICommandQueue> graphics_queue_;
        std::mutex graphics_queue_mutex_;
    };

    class VulkanRHITimestampQueryPool final
        : public RHIBackendObject<RHIBackend::Vulkan,
                                  VulkanRHITimestampQueryPool,
                                  IRHITimestampQueryPool> {
    public:
        VulkanRHITimestampQueryPool(
            VkDevice device, double timestamp_period_nanoseconds,
            uint32_t query_count);
        ~VulkanRHITimestampQueryPool() override;

        uint32_t GetQueryCount() const override { return query_count_; }
        double GetTimestampPeriodNanoseconds() const override {
            return timestamp_period_nanoseconds_;
        }
        bool GetResults(std::vector<uint64_t>* out_ticks,
                        uint32_t first_query = 0,
                        uint32_t query_count = 0) override;
        bool Reset(uint32_t first_query, uint32_t query_count);

        bool IsValid() const { return query_pool_ != VK_NULL_HANDLE; }
        VkQueryPool NativeHandle() const { return query_pool_; }

    private:
        VkDevice device_ = VK_NULL_HANDLE;
        VkQueryPool query_pool_ = VK_NULL_HANDLE;
        double timestamp_period_nanoseconds_ = 1.0;
        uint32_t query_count_ = 0;
    };
}
