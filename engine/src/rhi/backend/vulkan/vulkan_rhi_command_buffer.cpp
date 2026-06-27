#include "vulkan_rhi_command_buffer.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_sync.h"
#include "vulkan_rhi_buffer.h"
#include "vulkan_rhi_texture.h"
#include "leisure/rhi/rhi_pipeline.h"
#include <leisure/core/logger.h>
#include <vulkan/vulkan.h>

#include <vk_mem_alloc.h>

namespace leisure {
    namespace {
        VkPipelineBindPoint ToVkBindPoint(RHIPipelineBindPoint bind_point) {
            return bind_point == RHIPipelineBindPoint::Compute ?
                VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS;
        }

        VkImageLayout ToVkImageLayout(RHITextureState state, bool depth) {
            switch (state) {
                case RHITextureState::ShaderRead:
                    return depth ?
                        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL :
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                case RHITextureState::ColorAttachment:
                    return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                case RHITextureState::DepthAttachment:
                    return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                case RHITextureState::Undefined:
                default:
                    return VK_IMAGE_LAYOUT_UNDEFINED;
            }
        }

        VkAccessFlags AccessForState(RHITextureState state) {
            switch (state) {
                case RHITextureState::ShaderRead:
                    return VK_ACCESS_SHADER_READ_BIT;
                case RHITextureState::ColorAttachment:
                    return VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                case RHITextureState::DepthAttachment:
                    return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                case RHITextureState::Undefined:
                default:
                    return 0;
            }
        }

        VkPipelineStageFlags StageForState(RHITextureState state) {
            switch (state) {
                case RHITextureState::ShaderRead:
                    return VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                case RHITextureState::ColorAttachment:
                    return VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
                case RHITextureState::DepthAttachment:
                    return VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                case RHITextureState::Undefined:
                default:
                    return VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            }
        }
    }

    class VulkanRHICommandBuffer::Impl {
    public:
        /**
         * @brief Constructs the implementation.
         * 
         * @param device Parent Vulkan RHI device.
         * @param command_pool Vulkan command pool to allocate from.
         */
        Impl(VulkanRHIDevice* device, void* command_pool)
            : vulkan_device_(device)
            , logical_device_(static_cast<VkDevice>(device->GetNativeDevice()))
            , command_pool_(static_cast<VkCommandPool>(command_pool))
            , command_buffer_(VK_NULL_HANDLE) {
            
            // Allocate command buffer from pool
            VkCommandBufferAllocateInfo alloc_info{};
            alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            alloc_info.commandPool = command_pool_;
            alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            alloc_info.commandBufferCount = 1;

            if (vkAllocateCommandBuffers(
                    logical_device_,
                    &alloc_info,
                    &command_buffer_) != VK_SUCCESS) {
                LOG_ERROR("Failed to allocate command buffer");
            }
        }

        /**
         * @brief Destroys the implementation and frees resources.
         */
        ~Impl() {
            if (command_buffer_ != VK_NULL_HANDLE && command_pool_ != VK_NULL_HANDLE) {
                vkFreeCommandBuffers(
                    logical_device_,
                    command_pool_,
                    1,
                    &command_buffer_);
                command_buffer_ = VK_NULL_HANDLE;
            }
        }

        /**
         * @brief Begins recording commands.
         * 
         * @return true if recording begins successfully.
         */
        bool Begin() {
            VkCommandBufferBeginInfo begin_info{};
            begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            // Don't use ONE_TIME_SUBMIT_BIT - we reuse command buffers across frames

            if (vkBeginCommandBuffer(command_buffer_, &begin_info) != VK_SUCCESS) {
                LOG_ERROR("Failed to begin command buffer recording");
                return false;
            }

            return true;
        }

        /**
         * @brief Sets the depth attachment image and image view.
         */
        void SetDepthAttachment(void* depth_image, void* depth_image_view) {
            depth_image_ = static_cast<VkImage>(depth_image);
            depth_image_view_ = static_cast<VkImageView>(depth_image_view);
        }

        /**
         * @brief Resets the command buffer.
         */
        void Reset() {
            vkResetCommandBuffer(command_buffer_, 0);
        }

        /**
         * @brief Ends recording commands.
         * 
         * @return true if recording ends successfully.
         */
        bool End() {
            if (vkEndCommandBuffer(command_buffer_) != VK_SUCCESS) {
                LOG_ERROR("Failed to end command buffer recording");
                return false;
            }

            return true;
        }

        /**
         * @brief Clears the render target with specified color.
         * 
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        bool Clear(const float clear_color[4]) {
            // Placeholder for future implementation
            return true;
        }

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
        bool BeginRendering(void* image_view, void* image, uint32_t width, uint32_t height, const float clear_color[4]) {
            VkImageView vk_image_view = static_cast<VkImageView>(image_view);
            VkImage vk_image = static_cast<VkImage>(image);

            // The first backbuffer pass in a frame clears from UNDEFINED.
            // Later overlay passes load the image after a previous pass has
            // transitioned it to PRESENT_SRC_KHR.
            VkImageMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.srcAccessMask = 0;
            barrier.dstAccessMask =
                VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.oldLayout = clear_color ?
                VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = vk_image;
            barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            barrier.subresourceRange.baseMipLevel = 0;
            barrier.subresourceRange.levelCount = 1;
            barrier.subresourceRange.baseArrayLayer = 0;
            barrier.subresourceRange.layerCount = 1;

            vkCmdPipelineBarrier(
                command_buffer_,
                clear_color ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT :
                    VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                0,
                0, nullptr,
                0, nullptr,
                1, &barrier
            );

            // Transition depth image layout if present
            if (depth_image_ != VK_NULL_HANDLE) {
                VkImageMemoryBarrier depth_barrier{};
                depth_barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                depth_barrier.srcAccessMask = 0;
                depth_barrier.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                depth_barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                depth_barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                depth_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                depth_barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                depth_barrier.image = depth_image_;
                depth_barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
                depth_barrier.subresourceRange.baseMipLevel = 0;
                depth_barrier.subresourceRange.levelCount = 1;
                depth_barrier.subresourceRange.baseArrayLayer = 0;
                depth_barrier.subresourceRange.layerCount = 1;

                vkCmdPipelineBarrier(
                    command_buffer_,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    0,
                    0, nullptr,
                    0, nullptr,
                    1, &depth_barrier
                );
            }

            VkRenderingAttachmentInfo color_attachment{};
            color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_attachment.imageView = vk_image_view;
            color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

            if (clear_color) {
                color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                color_attachment.clearValue.color = {{clear_color[0], clear_color[1], clear_color[2], clear_color[3]}};
            } else {
                color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            }

            color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

            VkRenderingAttachmentInfo depth_attachment{};
            VkRenderingAttachmentInfo* p_depth_attachment = nullptr;
            if (depth_image_view_ != VK_NULL_HANDLE) {
                depth_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
                depth_attachment.imageView = depth_image_view_;
                depth_attachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                depth_attachment.clearValue.depthStencil = {1.0f, 0};
                p_depth_attachment = &depth_attachment;
            }

            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.flags = 0;
            rendering_info.renderArea.offset = {0, 0};
            rendering_info.renderArea.extent = {width, height};
            rendering_info.layerCount = 1;
            rendering_info.viewMask = 0;
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachments = &color_attachment;
            rendering_info.pDepthAttachment = p_depth_attachment;

            vkCmdBeginRendering(command_buffer_, &rendering_info);
            return true;
        }

        /**
         * @brief Ends the current dynamic rendering pass.
         * 
         * @param image Native image handle (VkImage for Vulkan) to transition to PRESENT_SRC_KHR.
         * @return true if end succeeds.
         */
        bool EndRendering(void* image) {
            vkCmdEndRendering(command_buffer_);

            if (image) {
                VkImage vk_image = static_cast<VkImage>(image);

                // Transition image layout from COLOR_ATTACHMENT_OPTIMAL to PRESENT_SRC_KHR
                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                barrier.dstAccessMask = 0;
                barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.image = vk_image;
                barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                barrier.subresourceRange.baseMipLevel = 0;
                barrier.subresourceRange.levelCount = 1;
                barrier.subresourceRange.baseArrayLayer = 0;
                barrier.subresourceRange.layerCount = 1;

                vkCmdPipelineBarrier(
                    command_buffer_,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                    0,
                    0, nullptr,
                    0, nullptr,
                    1, &barrier
                );
            }

            return true;
        }

        /**
         * @brief Clears a specific image view with specified color and render area.
         * 
         * This method is deprecated - use BeginRendering + EndRendering instead.
         * Kept for backward compatibility.
         * 
         * @param image_view Native image view handle (VkImageView for Vulkan).
         * @param width Render area width.
         * @param height Render area height.
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        bool ClearImageView(void* image_view, uint32_t width, uint32_t height, const float clear_color[4]) {
            VkImageView vk_image_view = static_cast<VkImageView>(image_view);

            VkRenderingAttachmentInfo color_attachment{};
            color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_attachment.imageView = vk_image_view;
            color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            color_attachment.clearValue.color = {{clear_color[0], clear_color[1], clear_color[2], clear_color[3]}};

            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.flags = 0;
            rendering_info.renderArea.offset = {0, 0};
            rendering_info.renderArea.extent = {width, height};
            rendering_info.layerCount = 1;
            rendering_info.viewMask = 0;
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachments = &color_attachment;

            vkCmdBeginRendering(command_buffer_, &rendering_info);
            vkCmdEndRendering(command_buffer_);

            return true;
        }

        /**
         * @brief Binds a graphics pipeline.
         * 
         * @param pipeline Native pipeline handle (VkPipeline for Vulkan).
         * @return true if binding succeeds.
         */
        bool BindPipeline(void* pipeline, RHIPipelineBindPoint bind_point) {
            VkPipeline vk_pipeline = static_cast<VkPipeline>(pipeline);
            vkCmdBindPipeline(command_buffer_, ToVkBindPoint(bind_point), vk_pipeline);
            return true;
        }

        /**
         * @brief Binds a vertex buffer.
         * 
         * @param binding Binding index.
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        bool BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer, uint64_t offset) {
            VkBuffer vk_buffer = buffer ? static_cast<VulkanRHIBuffer*>(buffer)->NativeBuffer() : VK_NULL_HANDLE;
            VkDeviceSize offsets[] = {static_cast<VkDeviceSize>(offset)};
            vkCmdBindVertexBuffers(command_buffer_, binding, 1, &vk_buffer, offsets);
            return true;
        }

        /**
         * @brief Binds an index buffer.
         * 
         * @param buffer Native buffer handle (VkBuffer for Vulkan).
         * @param offset Offset in bytes from the start of the buffer.
         * @return true if binding succeeds.
         */
        bool BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) {
            VkBuffer vk_buffer = buffer ? static_cast<VulkanRHIBuffer*>(buffer)->NativeBuffer() : VK_NULL_HANDLE;
            vkCmdBindIndexBuffer(command_buffer_, vk_buffer, static_cast<VkDeviceSize>(offset), VK_INDEX_TYPE_UINT32);
            return true;
        }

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
        bool SetViewport(float x, float y, float width, float height, float min_depth, float max_depth) {
            VkViewport viewport{};
            viewport.x = x;
            viewport.y = y + height;
            viewport.width = width;
            viewport.height = -height;
            viewport.minDepth = min_depth;
            viewport.maxDepth = max_depth;
            
            vkCmdSetViewport(command_buffer_, 0, 1, &viewport);
            return true;
        }

        /**
         * @brief Sets the scissor rectangle.
         * 
         * @param x Scissor x offset.
         * @param y Scissor y offset.
         * @param width Scissor width.
         * @param height Scissor height.
         * @return true if setting succeeds.
         */
        bool SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) {
            VkRect2D scissor{};
            scissor.offset = {x, y};
            scissor.extent = {width, height};
            
            vkCmdSetScissor(command_buffer_, 0, 1, &scissor);
            return true;
        }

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
        bool PushConstants(void* pipeline_layout, uint32_t stage_flags, uint32_t offset, uint32_t size, const void* data) {
            // Map RHI stage flags to Vulkan shader stage flags
            VkShaderStageFlags vk_stage_flags = 0;
            if (stage_flags & 0x1) {  // Assuming bit 0 is vertex
                vk_stage_flags |= VK_SHADER_STAGE_VERTEX_BIT;
            }
            if (stage_flags & 0x2) {  // Assuming bit 1 is fragment
                vk_stage_flags |= VK_SHADER_STAGE_FRAGMENT_BIT;
            }
            if (stage_flags & 0x4) {
                vk_stage_flags |= VK_SHADER_STAGE_COMPUTE_BIT;
            }
            
            VkPipelineLayout vk_pipeline_layout = static_cast<VkPipelineLayout>(pipeline_layout);
            vkCmdPushConstants(
                command_buffer_,
                vk_pipeline_layout,
                vk_stage_flags,
                offset,
                size,
                data);
            return true;
        }

        /**
         * @brief Executes a draw command.
         * 
         * @param vertex_count Number of vertices to draw.
         * @param instance_count Number of instances to draw.
         * @param first_vertex Index of the first vertex.
         * @param first_instance Index of the first instance.
         * @return true if draw command is recorded successfully.
         */
        bool Draw(uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) {
            vkCmdDraw(command_buffer_, vertex_count, instance_count, first_vertex, first_instance);
            return true;
        }

        /**
         * @brief Executes a draw command with indexed vertices.
         * 
         * @param index_count Number of indices to draw.
         * @param instance_count Number of instances to draw.
         * @param first_index Index of the first index.
         * @param vertex_offset Value added to the vertex index.
         * @param first_instance Index of the first instance.
         * @return true if draw command is recorded successfully.
         */
        bool DrawIndexed(uint32_t index_count, uint32_t instance_count, 
                        uint32_t first_index, int32_t vertex_offset, 
                        uint32_t first_instance) {
            vkCmdDrawIndexed(command_buffer_, index_count, instance_count, first_index, vertex_offset, first_instance);
            return true;
        }

        /**
         * @brief Binds descriptor sets to the pipeline.
         */
        bool BindDescriptorSet(void* pipeline_layout, void* descriptor_set,
                               RHIPipelineBindPoint bind_point, uint32_t set_index) {
            VkPipelineLayout vk_layout = static_cast<VkPipelineLayout>(pipeline_layout);
            VkDescriptorSet vk_set = static_cast<VkDescriptorSet>(descriptor_set);

            if (vk_set != VK_NULL_HANDLE) {
                vkCmdBindDescriptorSets(command_buffer_, ToVkBindPoint(bind_point),
                                       vk_layout, set_index, 1, &vk_set, 0, nullptr);
            }
            return true;
        }

        bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                      uint32_t group_count_z) {
            vkCmdDispatch(command_buffer_, group_count_x, group_count_y, group_count_z);
            return true;
        }

        bool ComputeMemoryBarrier() {
            VkMemoryBarrier2 memory_barrier{};
            memory_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
            memory_barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            memory_barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            memory_barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            memory_barrier.dstAccessMask =
                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;

            VkDependencyInfo dependency{};
            dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dependency.memoryBarrierCount = 1;
            dependency.pMemoryBarriers = &memory_barrier;
            vkCmdPipelineBarrier2(command_buffer_, &dependency);
            return true;
        }

        bool TransitionTexture(IRHITexture* texture, uint32_t layer,
                               RHITextureState state) {
            if (!texture || layer >= texture->GetLayerCount()) {
                return false;
            }
            const RHITextureState old_state = texture->GetState(layer);
            if (old_state == state) {
                return true;
            }
            const bool depth =
                texture->GetFormat() == RHITextureFormat::D32_SFLOAT;
            VkImageMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.srcAccessMask = AccessForState(old_state);
            barrier.dstAccessMask = AccessForState(state);
            barrier.oldLayout = ToVkImageLayout(old_state, depth);
            barrier.newLayout = ToVkImageLayout(state, depth);
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = static_cast<VkImage>(texture->GetNativeImage());
            barrier.subresourceRange.aspectMask = depth ?
                VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            barrier.subresourceRange.baseMipLevel = 0;
            barrier.subresourceRange.levelCount = 1;
            barrier.subresourceRange.baseArrayLayer = layer;
            barrier.subresourceRange.layerCount = 1;
            vkCmdPipelineBarrier(
                command_buffer_, StageForState(old_state),
                StageForState(state), 0, 0, nullptr, 0, nullptr, 1, &barrier);
            texture->SetState(state, layer);
            return true;
        }

        bool BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                                 uint32_t width, uint32_t height,
                                 float clear_depth) {
            if (!texture || layer >= texture->GetLayerCount()) {
                return false;
            }

            VkImage image = static_cast<VkImage>(texture->GetNativeImage());
            VkImageView view =
                static_cast<VkImageView>(texture->GetNativeLayerView(layer));
            if (image == VK_NULL_HANDLE || view == VK_NULL_HANDLE) {
                return false;
            }

            if (!TransitionTexture(
                    texture, layer, RHITextureState::DepthAttachment)) {
                return false;
            }

            VkRenderingAttachmentInfo depth_attachment{};
            depth_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            depth_attachment.imageView = view;
            depth_attachment.imageLayout =
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            depth_attachment.clearValue.depthStencil = {clear_depth, 0};

            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.renderArea.extent = {width, height};
            rendering_info.layerCount = 1;
            rendering_info.colorAttachmentCount = 0;
            rendering_info.pDepthAttachment = &depth_attachment;
            vkCmdBeginRendering(command_buffer_, &rendering_info);
            return true;
        }

        bool EndDepthRendering(IRHITexture* texture, uint32_t layer) {
            if (!texture || layer >= texture->GetLayerCount()) {
                return false;
            }
            vkCmdEndRendering(command_buffer_);

            return TransitionTexture(
                texture, layer, RHITextureState::ShaderRead);
        }

        bool BeginTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture, uint32_t width, uint32_t height,
            const float clear_color[4], float clear_depth) {
            if (color_textures.empty()) {
                return false;
            }
            for (IRHITexture* color_texture : color_textures) {
                if (!color_texture ||
                    color_texture->GetFormat() == RHITextureFormat::D32_SFLOAT) {
                    return false;
                }
                if (!TransitionTexture(
                        color_texture, 0, RHITextureState::ColorAttachment)) {
                    return false;
                }
            }
            if (depth_texture &&
                !TransitionTexture(
                    depth_texture, 0, RHITextureState::DepthAttachment)) {
                return false;
            }

            std::vector<VkRenderingAttachmentInfo> color_attachments(
                color_textures.size());
            for (size_t i = 0; i < color_textures.size(); ++i) {
                VkRenderingAttachmentInfo& color_attachment =
                    color_attachments[i];
                color_attachment.sType =
                    VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
                color_attachment.imageView = static_cast<VkImageView>(
                    color_textures[i]->GetNativeImageView());
                color_attachment.imageLayout =
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                color_attachment.loadOp = clear_color ?
                    VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
                color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                if (clear_color) {
                    color_attachment.clearValue.color = {{
                        clear_color[0], clear_color[1],
                        clear_color[2], clear_color[3],
                    }};
                }
            }

            VkRenderingAttachmentInfo depth_attachment{};
            if (depth_texture) {
                depth_attachment.sType =
                    VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
                depth_attachment.imageView = static_cast<VkImageView>(
                    depth_texture->GetNativeImageView());
                depth_attachment.imageLayout =
                    VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                depth_attachment.clearValue.depthStencil = {clear_depth, 0};
            }

            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.renderArea.extent = {width, height};
            rendering_info.layerCount = 1;
            rendering_info.colorAttachmentCount =
                static_cast<uint32_t>(color_attachments.size());
            rendering_info.pColorAttachments = color_attachments.data();
            rendering_info.pDepthAttachment =
                depth_texture ? &depth_attachment : nullptr;
            vkCmdBeginRendering(command_buffer_, &rendering_info);
            return true;
        }

        bool BeginTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture,
            uint32_t width, uint32_t height, const float clear_color[4],
            float clear_depth) {
            std::vector<IRHITexture*> color_textures = {color_texture};
            return BeginTextureRendering(
                color_textures, depth_texture, width, height, clear_color,
                clear_depth);
        }

        bool EndTextureRendering(
            const std::vector<IRHITexture*>& color_textures,
            IRHITexture* depth_texture) {
            if (color_textures.empty()) {
                return false;
            }
            vkCmdEndRendering(command_buffer_);
            for (IRHITexture* color_texture : color_textures) {
                if (!TransitionTexture(
                        color_texture, 0, RHITextureState::ShaderRead)) {
                    return false;
                }
            }
            return !depth_texture || TransitionTexture(
                depth_texture, 0, RHITextureState::ShaderRead);
        }

        bool EndTextureRendering(
            IRHITexture* color_texture, IRHITexture* depth_texture) {
            std::vector<IRHITexture*> color_textures = {color_texture};
            return EndTextureRendering(color_textures, depth_texture);
        }

        /**
         * @brief Submits the command buffer to the GPU queue using Synchronization2.
         * 
         * @param wait_semaphore Semaphore to wait on before execution.
         * @param semaphore_to_signal Semaphore to signal after execution.
         * @param fence_to_signal Fence to signal when GPU finishes.
         * @return true if submission succeeds.
         */
        bool Submit(IRHISemaphore* wait_semaphore, IRHISemaphore* semaphore_to_signal, IRHIFence* fence_to_signal) {
            VkSemaphore wait_sem = wait_semaphore ? static_cast<VulkanRHISemaphore*>(wait_semaphore)->NativeHandle() : VK_NULL_HANDLE;
            VkSemaphore signal_sem = semaphore_to_signal ? static_cast<VulkanRHISemaphore*>(semaphore_to_signal)->NativeHandle() : VK_NULL_HANDLE;
            VkFence submit_fence = fence_to_signal ? static_cast<VulkanRHIFence*>(fence_to_signal)->NativeHandle() : VK_NULL_HANDLE;

            // Prepare semaphore wait info
            VkSemaphoreSubmitInfo wait_submit_info{};
            wait_submit_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            
            VkCommandBufferSubmitInfo cmd_submit_info{};
            cmd_submit_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
            cmd_submit_info.commandBuffer = command_buffer_;
            
            VkSemaphoreSubmitInfo signal_submit_info{};
            signal_submit_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            
            VkSubmitInfo2 submit_info{};
            submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
            submit_info.commandBufferInfoCount = 1;
            submit_info.pCommandBufferInfos = &cmd_submit_info;
            
            if (wait_sem != VK_NULL_HANDLE) {
                wait_submit_info.semaphore = wait_sem;
                wait_submit_info.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                submit_info.waitSemaphoreInfoCount = 1;
                submit_info.pWaitSemaphoreInfos = &wait_submit_info;
            }
            
            if (signal_sem != VK_NULL_HANDLE) {
                signal_submit_info.semaphore = signal_sem;
                signal_submit_info.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                submit_info.signalSemaphoreInfoCount = 1;
                submit_info.pSignalSemaphoreInfos = &signal_submit_info;
            }

            VkQueue graphics_queue = static_cast<VkQueue>(vulkan_device_->GetNativeGraphicsQueue());
            if (vkQueueSubmit2(graphics_queue, 1, &submit_info, submit_fence) != VK_SUCCESS) {
                LOG_ERROR("Failed to submit command buffer with Synchronization2");
                return false;
            }

            return true;
        }

    private:
        VulkanRHIDevice* vulkan_device_ = nullptr;
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkCommandPool command_pool_ = VK_NULL_HANDLE;
        VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
        VkImage depth_image_ = VK_NULL_HANDLE;
        VkImageView depth_image_view_ = VK_NULL_HANDLE;

    public:
        VkCommandBuffer NativeHandle() const { return command_buffer_; }
    };

    VulkanRHICommandBuffer::VulkanRHICommandBuffer(VulkanRHIDevice* device, void* command_pool)
        : impl_(std::make_unique<Impl>(device, command_pool)) {
    }

    VulkanRHICommandBuffer::~VulkanRHICommandBuffer() = default;

    bool VulkanRHICommandBuffer::Begin() {
        return impl_->Begin();
    }

    bool VulkanRHICommandBuffer::End() {
        return impl_->End();
    }

    bool VulkanRHICommandBuffer::Clear(const float clear_color[4]) {
        return impl_->Clear(clear_color);
    }

    bool VulkanRHICommandBuffer::ClearImageView(void* image_view, uint32_t width, uint32_t height, const float clear_color[4]) {
        return impl_->ClearImageView(image_view, width, height, clear_color);
    }

    bool VulkanRHICommandBuffer::BeginRendering(void* image_view, void* image, uint32_t width, uint32_t height, const float clear_color[4]) {
        return impl_->BeginRendering(image_view, image, width, height, clear_color);
    }

    bool VulkanRHICommandBuffer::EndRendering(void* image) {
        return impl_->EndRendering(image);
    }

    bool VulkanRHICommandBuffer::BindPipeline(void* pipeline, RHIPipelineBindPoint bind_point) {
        return impl_->BindPipeline(pipeline, bind_point);
    }

    bool VulkanRHICommandBuffer::BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer, uint64_t offset) {
        return impl_->BindVertexBuffer(binding, buffer, offset);
    }

    bool VulkanRHICommandBuffer::BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) {
        return impl_->BindIndexBuffer(buffer, offset);
    }

    bool VulkanRHICommandBuffer::SetViewport(float x, float y, float width, float height, float min_depth, float max_depth) {
        return impl_->SetViewport(x, y, width, height, min_depth, max_depth);
    }

    bool VulkanRHICommandBuffer::SetScissor(int32_t x, int32_t y, uint32_t width, uint32_t height) {
        return impl_->SetScissor(x, y, width, height);
    }

    bool VulkanRHICommandBuffer::PushConstants(void* pipeline_layout, uint32_t stage_flags, uint32_t offset, uint32_t size, const void* data) {
        return impl_->PushConstants(pipeline_layout, stage_flags, offset, size, data);
    }

    bool VulkanRHICommandBuffer::Draw(uint32_t vertex_count, uint32_t instance_count, 
                                     uint32_t first_vertex, uint32_t first_instance) {
        return impl_->Draw(vertex_count, instance_count, first_vertex, first_instance);
    }

    bool VulkanRHICommandBuffer::DrawIndexed(uint32_t index_count, uint32_t instance_count, 
                                            uint32_t first_index, int32_t vertex_offset, 
                                            uint32_t first_instance) {
        return impl_->DrawIndexed(index_count, instance_count, first_index, vertex_offset, first_instance);
    }

    void VulkanRHICommandBuffer::Reset() {
        impl_->Reset();
    }

    void VulkanRHICommandBuffer::SetDepthAttachment(void* depth_image, void* depth_image_view) {
        impl_->SetDepthAttachment(depth_image, depth_image_view);
    }

    bool VulkanRHICommandBuffer::BindDescriptorSet(void* pipeline_layout, void* descriptor_set,
                                                   RHIPipelineBindPoint bind_point,
                                                   uint32_t set_index) {
        return impl_->BindDescriptorSet(
            pipeline_layout, descriptor_set, bind_point, set_index);
    }

    bool VulkanRHICommandBuffer::Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                                          uint32_t group_count_z) {
        return impl_->Dispatch(group_count_x, group_count_y, group_count_z);
    }

    bool VulkanRHICommandBuffer::ComputeMemoryBarrier() {
        return impl_->ComputeMemoryBarrier();
    }

    bool VulkanRHICommandBuffer::BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                                                     uint32_t width, uint32_t height,
                                                     float clear_depth) {
        return impl_->BeginDepthRendering(texture, layer, width, height, clear_depth);
    }

    bool VulkanRHICommandBuffer::EndDepthRendering(IRHITexture* texture, uint32_t layer) {
        return impl_->EndDepthRendering(texture, layer);
    }

    bool VulkanRHICommandBuffer::BeginTextureRendering(
        IRHITexture* color_texture, IRHITexture* depth_texture,
        uint32_t width, uint32_t height, const float clear_color[4],
        float clear_depth) {
        return impl_->BeginTextureRendering(
            color_texture, depth_texture, width, height,
            clear_color, clear_depth);
    }

    bool VulkanRHICommandBuffer::BeginTextureRendering(
        const std::vector<IRHITexture*>& color_textures,
        IRHITexture* depth_texture, uint32_t width, uint32_t height,
        const float clear_color[4], float clear_depth) {
        return impl_->BeginTextureRendering(
            color_textures, depth_texture, width, height,
            clear_color, clear_depth);
    }

    bool VulkanRHICommandBuffer::EndTextureRendering(
        IRHITexture* color_texture, IRHITexture* depth_texture) {
        return impl_->EndTextureRendering(color_texture, depth_texture);
    }

    bool VulkanRHICommandBuffer::EndTextureRendering(
        const std::vector<IRHITexture*>& color_textures,
        IRHITexture* depth_texture) {
        return impl_->EndTextureRendering(color_textures, depth_texture);
    }

    bool VulkanRHICommandBuffer::Submit(IRHISemaphore* wait_semaphore, IRHISemaphore* semaphore_to_signal, IRHIFence* fence_to_signal) {
        return impl_->Submit(wait_semaphore, semaphore_to_signal, fence_to_signal);
    }

    VkCommandBuffer VulkanRHICommandBuffer::NativeHandle() const {
        return impl_->NativeHandle();
    }
}
