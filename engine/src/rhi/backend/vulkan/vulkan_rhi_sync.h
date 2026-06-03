#pragma once

#include "leisure/rhi/rhi_sync.h"
#include <vulkan/vulkan.h>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Vulkan-based semaphore implementation.
     */
    class VulkanRHISemaphore : public IRHISemaphore {
    public:
        /**
         * @brief Constructs a Vulkan semaphore.
         * 
         * @param device RHI device for resource creation.
         */
        explicit VulkanRHISemaphore(IRHIDevice* device);

        /**
         * @brief Destroys the semaphore.
         */
        ~VulkanRHISemaphore() override;

        inline VkSemaphore NativeHandle() const {
            return semaphore_;
        }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkSemaphore semaphore_ = VK_NULL_HANDLE;
    };

    inline VkSemaphore ToVulkanSemaphore(IRHISemaphore* semaphore) {
        if (!semaphore) {
            return VK_NULL_HANDLE;
        }
        VulkanRHISemaphore* vk_semaphore = static_cast<VulkanRHISemaphore*>(semaphore);
        return vk_semaphore->NativeHandle();
    }

    /**
     * @brief Vulkan-based fence implementation.
     */
    class VulkanRHIFence : public IRHIFence {
    public:
        /**
         * @brief Constructs a Vulkan fence.
         * 
         * @param device RHI device for resource creation.
         * @param signaled Initial state of the fence.
         */
        VulkanRHIFence(IRHIDevice* device, bool signaled = false);

        /**
         * @brief Destroys the fence.
         */
        ~VulkanRHIFence() override;

        /**
         * @brief Waits for the fence to be signaled.
         * 
         * @param timeout Timeout in nanoseconds. Use UINT64_MAX for infinite wait.
         * @return true if fence was signaled, false if timeout occurred.
         */
        bool Wait(uint64_t timeout = UINT64_MAX) override;

        /**
         * @brief Resets the fence to unsignaled state.
         */
        void Reset() override;

        inline VkFence NativeHandle() const {
            return fence_;
        }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkFence fence_ = VK_NULL_HANDLE;
    };

    inline VkFence ToVulkanFence(IRHIFence* fence) {
        if (!fence) {
            return VK_NULL_HANDLE;
        }
        VulkanRHIFence* vk_fence = static_cast<VulkanRHIFence*>(fence);
        return vk_fence->NativeHandle();
    }
}
