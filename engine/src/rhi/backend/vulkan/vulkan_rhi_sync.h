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

        /**
         * @brief Gets the native Vulkan semaphore handle.
         * 
         * @return void* VkSemaphore pointer.
         */
        void* GetNativeHandle() const override;

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkSemaphore semaphore_ = VK_NULL_HANDLE;
    };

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

        /**
         * @brief Gets the native Vulkan fence handle.
         * 
         * @return void* VkFence pointer.
         */
        void* GetNativeHandle() const override;

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkFence fence_ = VK_NULL_HANDLE;
    };
}
