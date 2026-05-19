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
         * @brief Binds a graphics pipeline.
         * 
         * @param pipeline Native pipeline handle (VkPipeline for Vulkan).
         * @return true if binding succeeds.
         */
        virtual bool BindPipeline(void* pipeline) = 0;

        /**
         * @brief Binds a vertex buffer.
         * 
         * @param binding Binding index.
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        virtual bool BindVertexBuffer(uint32_t binding, void* buffer, uint64_t offset) = 0;

        /**
         * @brief Executes a draw command.
         * 
         * @param vertex_count Number of vertices to draw.
         * @param instance_count Number of instances to draw (default: 1).
         * @param first_vertex Index of the first vertex (default: 0).
         * @param first_instance Index of the first instance (default: 0).
         * @return true if draw command is recorded successfully.
         */
        virtual bool Draw(uint32_t vertex_count, uint32_t instance_count = 1, 
                         uint32_t first_vertex = 0, uint32_t first_instance = 0) = 0;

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
         * @brief Resets the command buffer to initial state.
         * 
         * This should be called before Begin() to ensure the command buffer
         * is in a valid state for recording new commands.
         */
        virtual void Reset() = 0;

        /**
         * @brief Gets the native command buffer handle (backend-specific).
         * 
         * @return void* Native handle (VkCommandBuffer for Vulkan).
         */
        virtual void* GetNativeHandle() const = 0;

    protected:
        IRHICommandBuffer() = default;
    };
}
