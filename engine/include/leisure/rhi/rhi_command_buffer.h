#pragma once

#include <cstdint>
#include <vector>

namespace leisure {

    class IRHISemaphore;
    class IRHIFence;
    class IRHIBuffer;
    class IRHITexture;
    enum class RHIPipelineBindPoint : uint32_t;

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
         * This should be called inside an active render pass (between BeginRendering and EndRendering).
         * 
         * @param image_view Native image view handle (VkImageView for Vulkan).
         * @param width Render area width.
         * @param height Render area height.
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        virtual bool ClearImageView(void* image_view, uint32_t width, uint32_t height, const float clear_color[4]) = 0;

        /**
         * @brief Begins a dynamic rendering pass.
         * 
         * @param image_view Native image view handle (VkImageView for Vulkan).
         * @param image Native image handle (VkImage for Vulkan, for layout transitions).
         * @param width Render area width.
         * @param height Render area height.
         * @param clear_color Optional clear color (nullptr to load existing content).
         * @return true if begin succeeds.
         */
        virtual bool BeginRendering(void* image_view, void* image, uint32_t width, uint32_t height, const float clear_color[4] = nullptr) = 0;

        /**
         * @brief Ends the current dynamic rendering pass and transitions image layout to PRESENT_SRC_KHR.
         * 
         * @param image Native image handle (VkImage for Vulkan) to transition to PRESENT_SRC_KHR.
         * @return true if end succeeds.
         */
        virtual bool EndRendering(void* image) = 0;

        /**
         * @brief Binds a graphics pipeline.
         * 
         * @param pipeline Native pipeline handle (VkPipeline for Vulkan).
         * @return true if binding succeeds.
         */
        virtual bool BindPipeline(void* pipeline, RHIPipelineBindPoint bind_point) = 0;

        /**
         * @brief Binds a vertex buffer.
         * 
         * @param binding Binding index.
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        virtual bool BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer, uint64_t offset) = 0;

        /**
         * @brief Binds an index buffer.
         * 
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        virtual bool BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) = 0;

        /**
         * @brief Sets the viewport state.
         * 
         * @param x Viewport x offset.
         * @param y Viewport y offset.
         * @param width Viewport width.
         * @param height Viewport height.
         * @param min_depth Minimum depth value (0.0 to 1.0).
         * @param max_depth Maximum depth value (0.0 to 1.0).
         * @return true if setting succeeds.
         */
        virtual bool SetViewport(float x, float y, float width, float height, float min_depth = 0.0f, float max_depth = 1.0f) = 0;

        /**
         * @brief Sets the scissor rectangle.
         * 
         * @param x Scissor x offset.
         * @param y Scissor y offset.
         * @param width Scissor width.
         * @param height Scissor height.
         * @return true if setting succeeds.
         */
        virtual bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) = 0;

        /**
         * @brief Pushes constant data to the pipeline.
         * 
         * @param pipeline_layout Native pipeline layout handle (VkPipelineLayout for Vulkan).
         * @param stage_flags Shader stage flags where constants are accessible.
         * @param offset Offset in bytes within the push constants range.
         * @param size Size of data in bytes.
         * @param data Pointer to the data.
         * @return true if pushing succeeds.
         */
        virtual bool PushConstants(void* pipeline_layout, uint32_t stage_flags, uint32_t offset, uint32_t size, const void* data) = 0;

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
         * @brief Executes a draw command with indexed vertices.
         * 
         * @param index_count Number of indices to draw.
         * @param instance_count Number of instances to draw (default: 1).
         * @param first_index Index of the first index (default: 0).
         * @param vertex_offset Value added to the vertex index before indexing into the vertex buffer (default: 0).
         * @param first_instance Index of the first instance (default: 0).
         * @return true if draw command is recorded successfully.
         */
        virtual bool DrawIndexed(uint32_t index_count, uint32_t instance_count = 1, 
                                uint32_t first_index = 0, int32_t vertex_offset = 0, 
                                uint32_t first_instance = 0) = 0;

        /**
         * @brief Binds descriptor sets to the pipeline.
         *
         * @param pipeline_layout Native pipeline layout handle.
         * @param descriptor_set Native descriptor set handle.
         * @return true if binding succeeds.
         */
        virtual bool BindDescriptorSet(void* pipeline_layout, void* descriptor_set,
                                       RHIPipelineBindPoint bind_point,
                                       uint32_t set_index = 0) = 0;

        /**
         * @brief Dispatches compute workgroups.
         */
        virtual bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                              uint32_t group_count_z) = 0;

        /**
         * @brief Makes compute shader writes visible to subsequent GPU commands.
         */
        virtual bool ComputeMemoryBarrier() = 0;

        /**
         * @brief Begins a depth-only rendering pass targeting one texture layer.
         */
        virtual bool BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                                         uint32_t width, uint32_t height,
                                         float clear_depth = 1.0f) = 0;

        /**
         * @brief Ends a depth-only pass and makes the layer shader-readable.
         */
        virtual bool EndDepthRendering(IRHITexture* texture, uint32_t layer) = 0;

        /**
         * @brief Begins rendering into engine-owned color/depth textures.
         */
        virtual bool BeginTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture,
            uint32_t width, uint32_t height,
            const float clear_color[4] = nullptr,
            float clear_depth = 1.0f) = 0;
        virtual bool BeginTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture, uint32_t width, uint32_t height,
            const float clear_color[4] = nullptr,
            float clear_depth = 1.0f) = 0;

        /**
         * @brief Ends texture rendering and makes written attachments readable.
         */
        virtual bool EndTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture) = 0;
        virtual bool EndTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture) = 0;

        /**
         * @brief Submits the command buffer to the GPU queue.
         * 
         * @param wait_semaphore Semaphore to wait on before execution (can be nullptr).
         * @param semaphore_to_signal Semaphore to signal after execution (can be nullptr).
         * @param fence_to_signal Fence to signal when GPU finishes (can be nullptr).
         * @return true if submission succeeds.
         */
        virtual bool Submit(IRHISemaphore* wait_semaphore, IRHISemaphore* semaphore_to_signal, IRHIFence* fence_to_signal) = 0;

        /**
         * @brief Sets the depth attachment for dynamic rendering.
         *
         * @param depth_image Native depth image handle (VkImage for Vulkan).
         * @param depth_image_view Native depth image view handle (VkImageView for Vulkan).
         */
        virtual void SetDepthAttachment(void* depth_image, void* depth_image_view) = 0;

        /**
         * @brief Resets the command buffer to initial state.
         * 
         * This should be called before Begin() to ensure the command buffer
         * is in a valid state for recording new commands.
         */
        virtual void Reset() = 0;

    protected:
        IRHICommandBuffer() = default;
    };
}
