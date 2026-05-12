#pragma once

#include <cstdint>

namespace leisure {
    /**
     * @brief Abstract interface for command buffer management.
     * 
     * Provides a backend-independent abstraction for:
     * - Command buffer allocation and deallocation
     * - Recording rendering commands (clear, draw, bind pipeline, etc.)
     * - Submitting commands to GPU queues
     * - Synchronization with semaphores and fences
     */
    class IRHICommandBuffer {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHICommandBuffer() = default;

        /**
         * @brief Begins recording commands into the command buffer.
         * 
         * @return true if recording begins successfully.
         */
        virtual bool Begin() = 0;

        /**
         * @brief Ends recording commands.
         * 
         * @return true if recording ends successfully.
         */
        virtual bool End() = 0;

        /**
         * @brief Clears the render target with specified color.
         * 
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        virtual bool Clear(const float clear_color[4]) = 0;

        /**
         * @brief Clears a specific image view with specified color and render area.
         * 
         * @param image_view Native image view handle (VkImageView for Vulkan).
         * @param width Render area width.
         * @param height Render area height.
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        virtual bool ClearImageView(void* image_view, uint32_t width, uint32_t height, const float clear_color[4]) = 0;

        /**
         * @brief Submits the command buffer to the GPU queue.
         * 
         * @param wait_semaphore Semaphore to wait on before execution (can be nullptr).
         * @param signal_semaphore Semaphore to signal after execution (can be nullptr).
         * @param fence Fence to signal when GPU finishes (can be nullptr).
         * @return true if submission succeeds.
         */
        virtual bool Submit(void* wait_semaphore, void* signal_semaphore, void* fence) = 0;

        /**
         * @brief Resets the command buffer for reuse.
         * 
         * @return true if reset succeeds.
         */
        virtual bool Reset() = 0;

    protected:
        IRHICommandBuffer() = default;
    };
}
