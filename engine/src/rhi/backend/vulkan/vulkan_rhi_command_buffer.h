#pragma once

#include "leisure/rhi/rhi_command_buffer.h"
#include <memory>

namespace leisure {
    class VulkanRHIDevice;

    /**
     * @brief Vulkan-based command buffer implementation.
     * 
     * Implements IRHICommandBuffer interface using Vulkan API.
     * Supports Dynamic Rendering and modern Vulkan features.
     */
    class VulkanRHICommandBuffer : public IRHICommandBuffer {
    public:
        /**
         * @brief Constructs a VulkanRHICommandBuffer object.
         * 
         * @param device Parent Vulkan RHI device.
         * @param command_pool Vulkan command pool to allocate from.
         */
        VulkanRHICommandBuffer(VulkanRHIDevice* device, void* command_pool);

        /**
         * @brief Destroys the VulkanRHICommandBuffer object.
         */
        ~VulkanRHICommandBuffer() override;

        /**
         * @brief Begins recording commands into the command buffer.
         * 
         * @return true if recording begins successfully.
         */
        bool Begin() override;

        /**
         * @brief Ends recording commands.
         * 
         * @return true if recording ends successfully.
         */
        bool End() override;

        /**
         * @brief Clears the render target with specified color.
         * 
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        bool Clear(const float clear_color[4]) override;

        /**
         * @brief Clears a specific image view with specified color and render area.
         * 
         * @param image_view Native image view handle (VkImageView for Vulkan).
         * @param width Render area width.
         * @param height Render area height.
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        bool ClearImageView(void* image_view, uint32_t width, uint32_t height, const float clear_color[4]) override;

        /**
         * @brief Submits the command buffer to the GPU queue.
         * 
         * @param wait_semaphore Semaphore to wait on before execution (can be nullptr).
         * @param signal_semaphore Semaphore to signal after execution (can be nullptr).
         * @param fence Fence to signal when GPU finishes (can be nullptr).
         * @return true if submission succeeds.
         */
        bool Submit(void* wait_semaphore, void* signal_semaphore, void* fence) override;

        /**
         * @brief Resets the command buffer for reuse.
         * 
         * @return true if reset succeeds.
         */
        bool Reset() override;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
