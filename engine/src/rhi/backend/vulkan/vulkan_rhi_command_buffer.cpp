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
            , command_pool_(static_cast<VkCommandPool>(command_pool))
            , command_buffer_(VK_NULL_HANDLE)
            , logical_device_(static_cast<VkDevice>(device->GetNativeDevice())) {
            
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
            // Note: This is a simplified clear implementation.
            // For full rendering, you would need image views and render passes.
            // This method records a clear command that will be executed when submitted.
            
            // TODO: Implement proper clear with dynamic rendering
            // For now, this is a placeholder for future extension
            
            return true;
        }

        /**
         * @brief Submits the command buffer to the GPU queue.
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

            VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

            VkSubmitInfo submit_info{};
            submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            
            if (wait_sem != VK_NULL_HANDLE) {
                submit_info.waitSemaphoreCount = 1;
                submit_info.pWaitSemaphores = &wait_sem;
                submit_info.pWaitDstStageMask = &wait_stage;
            }
            
            submit_info.commandBufferCount = 1;
            submit_info.pCommandBuffers = &command_buffer_;
            
            if (signal_sem != VK_NULL_HANDLE) {
                submit_info.signalSemaphoreCount = 1;
                submit_info.pSignalSemaphores = &signal_sem;
            }

            VkQueue graphics_queue = static_cast<VkQueue>(vulkan_device_->GetNativeGraphicsQueue());
            if (vkQueueSubmit(graphics_queue, 1, &submit_info, submit_fence) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to submit command buffer");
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
            if (vkResetCommandBuffer(command_buffer_, 0) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to reset command buffer");
                return false;
            }

            return true;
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

    bool VulkanRHICommandBuffer::Submit(void* wait_semaphore, void* signal_semaphore, void* fence) {
        return impl_->Submit(wait_semaphore, signal_semaphore, fence);
    }

    bool VulkanRHICommandBuffer::Reset() {
        return impl_->Reset();
    }
}
