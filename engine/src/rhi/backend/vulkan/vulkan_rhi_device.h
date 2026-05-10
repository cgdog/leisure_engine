#pragma once

#include "leisure/rhi/rhi_device.h"
#include <memory>

namespace leisure {
    /**
     * @brief Vulkan-based RHI device implementation.
     * 
     * Implements IRHIDevice interface using Vulkan API.
     * Supports Dynamic Rendering and modern Vulkan features.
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

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
