#pragma once

#include "leisure/rhi/rhi_device.h"
#include <memory>

// Forward declaration for VMA
struct VmaAllocator_T;
typedef struct VmaAllocator_T* VmaAllocator;

namespace leisure {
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
        RHIBackend GetBackend() const override { return RHIBackend::Vulkan; }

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

        /**
         * @brief Gets the native Vulkan instance handle.
         * 
         * @return void* VkInstance pointer.
         */
        void* GetNativeInstance() const override;

        /**
         * @brief Gets the native Vulkan logical device handle.
         * 
         * @return void* VkDevice pointer.
         */
        void* GetNativeDevice() const override;

        /**
         * @brief Gets the native Vulkan graphics queue handle.
         * 
         * @return void* VkQueue pointer.
         */
        void* GetNativeGraphicsQueue() const override;

        /**
         * @brief Gets the native Vulkan physical device handle.
         * 
         * @return void* VkPhysicalDevice pointer.
         */
        void* GetNativePhysicalDevice() const override;

        /**
         * @brief Gets the native Vulkan command pool handle.
         * 
         * @return void* VkCommandPool pointer.
         */
        void* GetNativeCommandPool() const override;
        uint32_t GetGraphicsQueueFamilyIndex() const override;
        bool SupportsTextureFormat(RHITextureFormat format) const override;

        /**
         * @brief Creates a new Vulkan command buffer.
         * 
         * @return std::unique_ptr<IRHICommandBuffer> New command buffer instance.
         */
        std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer() override;

        /**
         * @brief Creates a new Vulkan renderer.
         * 
         * @return std::unique_ptr<IRenderer> New renderer instance.
         */
        std::unique_ptr<IRenderer> CreateRenderer() override;

        /**
         * @brief Gets the VMA allocator handle.
         * 
         * @return void* VmaAllocator pointer.
         */
        void* GetVmaAllocator() const override;

        /**
         * @brief Gets the VMA allocator handle (internal method).
         * 
         * @return VmaAllocator VMA allocator pointer.
         */
        VmaAllocator GetVmaAllocatorInternal() const;

    private:

        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
