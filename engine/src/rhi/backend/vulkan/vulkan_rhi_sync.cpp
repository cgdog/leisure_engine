#include "vulkan_rhi_sync.h"
#include "vulkan_rhi_device.h"
#include <spdlog/spdlog.h>

namespace leisure {
    // ========== VulkanRHISemaphore Implementation ==========

    VulkanRHISemaphore::VulkanRHISemaphore(IRHIDevice* device) {
        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());
        
        VkSemaphoreCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        
        if (vkCreateSemaphore(logical_device_, &create_info, nullptr, &semaphore_) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to create Vulkan semaphore");
            semaphore_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHISemaphore::~VulkanRHISemaphore() {
        if (semaphore_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroySemaphore(logical_device_, semaphore_, nullptr);
            semaphore_ = VK_NULL_HANDLE;
        }
    }

    void* VulkanRHISemaphore::GetNativeHandle() const {
        return semaphore_;
    }

    // ========== VulkanRHIFence Implementation ==========

    VulkanRHIFence::VulkanRHIFence(IRHIDevice* device, bool signaled) {
        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());
        
        VkFenceCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (signaled) {
            create_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        }
        
        if (vkCreateFence(logical_device_, &create_info, nullptr, &fence_) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to create Vulkan fence");
            fence_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIFence::~VulkanRHIFence() {
        if (fence_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyFence(logical_device_, fence_, nullptr);
            fence_ = VK_NULL_HANDLE;
        }
    }

    bool VulkanRHIFence::Wait(uint64_t timeout) {
        if (fence_ == VK_NULL_HANDLE || logical_device_ == VK_NULL_HANDLE) {
            return false;
        }
        
        VkResult result = vkWaitForFences(logical_device_, 1, &fence_, VK_TRUE, timeout);
        return result == VK_SUCCESS;
    }

    void VulkanRHIFence::Reset() {
        if (fence_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkResetFences(logical_device_, 1, &fence_);
        }
    }

    void* VulkanRHIFence::GetNativeHandle() const {
        return fence_;
    }
}
