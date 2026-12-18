#pragma once

#include "leisure/rhi/rhi_command_buffer.h"
#include <vulkan/vulkan.h>
#include <memory>
#include <string_view>
#include <vector>

namespace leisure {
    class VulkanRHIDevice;

    /**
     * @brief Vulkan-based command buffer implementation.
     * 
     * Implements IRHICommandBuffer interface using Vulkan API.
     * Supports Dynamic Rendering and modern Vulkan features.
     */
    class VulkanRHICommandBuffer
        : public RHIBackendObject<RHIBackend::Vulkan,
                                  VulkanRHICommandBuffer,
                                  IRHICommandBuffer> {
    public:
        /**
         * @brief Constructs a VulkanRHICommandBuffer object.
         * 
         * @param device Parent Vulkan RHI device.
         * @param command_pool Vulkan command pool to allocate from.
         */
        VulkanRHICommandBuffer(VulkanRHIDevice* device,
                               const RHICommandBufferDesc& desc);

        /**
         * @brief Destroys the VulkanRHICommandBuffer object.
         */
        ~VulkanRHICommandBuffer() override;

        /**
         * @brief Begins recording commands into the command buffer.
         * 
         * @return true if recording begins successfully.
         */
        bool Begin(const RHICommandBufferBeginInfo& begin_info = {}) override;
        RHICommandBufferLevel GetLevel() const override;
        std::unique_ptr<IRHIImageReadback>
        RecordImageReadback(const RHIImageReadbackSource &source) override;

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
        bool BeginDebugLabel(std::string_view label) override;
        bool EndDebugLabel() override;

        bool BeginSwapchainRendering(
            IRHISwapchain* swapchain, uint32_t image_index,
            const float clear_color[4] = nullptr,
            bool use_depth_attachment = false,
            RHIRenderingContents contents =
                RHIRenderingContents::Inline) override;
        bool BeginSwapchainRendering(
            IRHISwapchain* swapchain, uint32_t image_index,
            const RHIAttachmentOps& color_ops,
            bool use_depth_attachment = false,
            const RHIAttachmentOps& depth_ops =
                RHIAttachmentOps::ClearDepthStore(1.0f),
            RHIRenderingContents contents =
                RHIRenderingContents::Inline) override;
        bool EndSwapchainRendering(
            IRHISwapchain* swapchain, uint32_t image_index) override;
        bool ExecuteSecondaryCommandBuffers(
            const std::vector<IRHICommandBuffer*>& command_buffers) override;
        void SetSwapchainDepthAttachment(
            IRHISwapchain* swapchain, bool enabled = true) override;

        bool BindPipeline(IRHIPipeline* pipeline) override;

        /**
         * @brief Binds a vertex buffer.
         * 
         * @param binding Binding index.
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        bool BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer, uint64_t offset) override;

        /**
         * @brief Binds an index buffer.
         * 
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        bool BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) override;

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
        bool SetViewport(float x, float y, float width, float height, float min_depth = 0.0f, float max_depth = 1.0f) override;

        /**
         * @brief Sets the scissor rectangle.
         * 
         * @param x Scissor x offset.
         * @param y Scissor y offset.
         * @param width Scissor width.
         * @param height Scissor height.
         * @return true if setting succeeds.
         */
        bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) override;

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
        bool SetTransientShaderData(IRHIPipeline* pipeline,
                                    uint32_t stage_flags, uint32_t offset,
                                    uint32_t size, const void* data) override;

        /**
         * @brief Executes a draw command.
         * 
         * @param vertex_count Number of vertices to draw.
         * @param instance_count Number of instances to draw (default: 1).
         * @param first_vertex Index of the first vertex (default: 0).
         * @param first_instance Index of the first instance (default: 0).
         * @return true if draw command is recorded successfully.
         */
        bool Draw(uint32_t vertex_count, uint32_t instance_count = 1, 
                 uint32_t first_vertex = 0, uint32_t first_instance = 0) override;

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
        bool DrawIndexed(uint32_t index_count, uint32_t instance_count = 1, 
                        uint32_t first_index = 0, int32_t vertex_offset = 0, 
                        uint32_t first_instance = 0) override;

        bool BindBindGroup(IRHIPipeline* pipeline, IRHIBindGroup* bind_group,
                           uint32_t set_index = 0) override;
        bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                      uint32_t group_count_z) override;
        bool ComputeMemoryBarrier() override;
        bool ResourceBarrier(
            const std::vector<RHITextureBarrier>& texture_barriers,
            const std::vector<RHIBufferBarrier>& buffer_barriers,
            const std::vector<RHIBackbufferBarrier>& backbuffer_barriers)
            override;
        bool ResetTimestampQueries(
            IRHITimestampQueryPool* query_pool,
            uint32_t first_query = 0, uint32_t query_count = 0) override;
        bool WriteTimestamp(
            IRHITimestampQueryPool* query_pool,
            uint32_t query_index) override;
        bool BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                                 uint32_t width, uint32_t height,
                                 float clear_depth = 1.0f,
                                 RHIRenderingContents contents =
                                     RHIRenderingContents::Inline) override;
        bool BeginDepthRendering(
            IRHITexture* texture, uint32_t layer,
                                 uint32_t width, uint32_t height,
                                 const RHIAttachmentOps& depth_ops,
                                 RHIRenderingContents contents =
                                     RHIRenderingContents::Inline) override;
        bool EndDepthRendering(IRHITexture* texture, uint32_t layer) override;
        bool BeginTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture,
                                   uint32_t width, uint32_t height,
                                   const float clear_color[4] = nullptr,
                                   float clear_depth = 1.0f,
                                   RHIRenderingContents contents =
                                       RHIRenderingContents::Inline) override;
        bool BeginTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture,
            uint32_t width, uint32_t height,
            const RHIAttachmentOps& color_ops,
            const RHIAttachmentOps& depth_ops =
                RHIAttachmentOps::ClearDepthStore(1.0f),
            RHIRenderingContents contents =
                RHIRenderingContents::Inline) override;
        bool BeginTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture, uint32_t width, uint32_t height,
            const float clear_color[4] = nullptr,
            float clear_depth = 1.0f,
            RHIRenderingContents contents =
                RHIRenderingContents::Inline) override;
        bool BeginTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture, uint32_t width, uint32_t height,
            const RHIAttachmentOps& color_ops,
            const RHIAttachmentOps& depth_ops =
                RHIAttachmentOps::ClearDepthStore(1.0f),
            RHIRenderingContents contents =
                RHIRenderingContents::Inline) override;
        bool EndTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture) override;
        bool EndTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture) override;

        /**
         * @brief Resets the command buffer for reuse.
         */
        void Reset() override;

        VkCommandBuffer NativeHandle() const;
    
    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
