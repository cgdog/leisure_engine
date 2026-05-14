#include "vulkan_rhi_command_buffer.h"
#include "vulkan_rhi_device.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>

#include <vk_mem_alloc.h>

namespace leisure {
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
                SPDLOG_ERROR("Failed to allocate command buffer");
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

            if (vkBeginCommandBuffer(command_buffer_, &begin_info) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to begin command buffer recording");
                return false;
            }

            return true;
        }

        /**
         * @brief Ends recording commands.
         * 
         * @return true if recording ends successfully.
         */
        bool End() {
            if (vkEndCommandBuffer(command_buffer_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to end command buffer recording");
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
         * @brief Clears a specific image view with specified color and render area.
         * 
         * @param image_view Native image view handle (VkImageView for Vulkan).
         * @param width Render area width.
         * @param height Render area height.
         * @param clear_color RGBA color values (0.0 - 1.0).
         * @return true if clear command is recorded successfully.
         */
        bool ClearImageView(void* image_view, uint32_t width, uint32_t height, const float clear_color[4]) {
            VkImageView vk_image_view = static_cast<VkImageView>(image_view);

            // Begin rendering with dynamic rendering API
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
        bool BindPipeline(void* pipeline) {
            VkPipeline vk_pipeline = static_cast<VkPipeline>(pipeline);
            vkCmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_pipeline);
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
        bool BindVertexBuffer(uint32_t binding, void* buffer, uint64_t offset) {
            VkBuffer vk_buffer = static_cast<VkBuffer>(buffer);
            VkDeviceSize offsets[] = {static_cast<VkDeviceSize>(offset)};
            vkCmdBindVertexBuffers(command_buffer_, binding, 1, &vk_buffer, offsets);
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
         * @brief Submits the command buffer to the GPU queue using Synchronization2.
         * 
         * @param wait_semaphore Semaphore to wait on before execution.
         * @param signal_semaphore Semaphore to signal after execution.
         * @param fence Fence to signal when GPU finishes.
         * @return true if submission succeeds.
         */
        bool Submit(void* wait_semaphore, void* signal_semaphore, void* fence) {
            VkSemaphore wait_sem = wait_semaphore ? static_cast<VkSemaphore>(wait_semaphore) : VK_NULL_HANDLE;
            VkSemaphore signal_sem = signal_semaphore ? static_cast<VkSemaphore>(signal_semaphore) : VK_NULL_HANDLE;
            VkFence submit_fence = fence ? static_cast<VkFence>(fence) : VK_NULL_HANDLE;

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
                wait_submit_info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
                submit_info.waitSemaphoreInfoCount = 1;
                submit_info.pWaitSemaphoreInfos = &wait_submit_info;
            }
            
            if (signal_sem != VK_NULL_HANDLE) {
                signal_submit_info.semaphore = signal_sem;
                signal_submit_info.stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
                submit_info.signalSemaphoreInfoCount = 1;
                submit_info.pSignalSemaphoreInfos = &signal_submit_info;
            }

            VkQueue graphics_queue = static_cast<VkQueue>(vulkan_device_->GetNativeGraphicsQueue());
            if (vkQueueSubmit2(graphics_queue, 1, &submit_info, submit_fence) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to submit command buffer with Synchronization2");
                return false;
            }

            return true;
        }

        /**
         * @brief Resets the command buffer for reuse.
         * 
         * @return true if reset succeeds.
         */
        bool Reset() {
            return vkResetCommandBuffer(command_buffer_, 0) == VK_SUCCESS;
        }

        /**
         * @brief Gets the native command buffer handle.
         * 
         * @return void* VkCommandBuffer pointer.
         */
        void* GetNativeHandle() const {
            return command_buffer_;
        }

    private:
        VulkanRHIDevice* vulkan_device_ = nullptr;
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkCommandPool command_pool_ = VK_NULL_HANDLE;
        VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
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

    bool VulkanRHICommandBuffer::BindPipeline(void* pipeline) {
        return impl_->BindPipeline(pipeline);
    }

    bool VulkanRHICommandBuffer::BindVertexBuffer(uint32_t binding, void* buffer, uint64_t offset) {
        return impl_->BindVertexBuffer(binding, buffer, offset);
    }

    bool VulkanRHICommandBuffer::Draw(uint32_t vertex_count, uint32_t instance_count, 
                                     uint32_t first_vertex, uint32_t first_instance) {
        return impl_->Draw(vertex_count, instance_count, first_vertex, first_instance);
    }

    bool VulkanRHICommandBuffer::Reset() {
        return impl_->Reset();
    }

    void* VulkanRHICommandBuffer::GetNativeHandle() const {
        return impl_->GetNativeHandle();
    }

    bool VulkanRHICommandBuffer::Submit(void* wait_semaphore, void* signal_semaphore, void* fence) {
        return impl_->Submit(wait_semaphore, signal_semaphore, fence);
    }
}
