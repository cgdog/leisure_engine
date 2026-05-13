#pragma once

#include <memory>
#include <cstdint>

namespace leisure {
    class IRHIDevice;
    class IRHISwapchain;
    class IRHICommandBuffer;

    /**
     * @brief Abstract interface for renderer management.
     * 
     * Provides a backend-independent abstraction for:
     * - Graphics pipeline creation and management
     * - Render pass/framebuffer setup
     * - Descriptor set management
     * - Drawing commands orchestration
     */
    class IRenderer {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRenderer() = default;

        /**
         * @brief Initializes the renderer with device and swapchain.
         * 
         * @param device RHI device for resource creation.
         * @param swapchain Swapchain for presentation targets.
         * @return true if initialization succeeds.
         */
        virtual bool Initialize(IRHIDevice* device, IRHISwapchain* swapchain) = 0;

        /**
         * @brief Renders a frame to the specified image.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Swapchain image index to render to.
         * @return true if rendering succeeds.
         */
        virtual bool RenderFrame(IRHICommandBuffer* command_buffer, uint32_t image_index) = 0;

        /**
         * @brief Waits for all GPU operations to complete.
         */
        virtual void WaitIdle() = 0;

        /**
         * @brief Cleans up all renderer resources.
         */
        virtual void Cleanup() = 0;

    protected:
        IRenderer() = default;
    };
}
