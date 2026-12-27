#pragma once

#include "leisure/rhi/rhi_queue.h"
#include "leisure/rhi/rhi_sync.h"

#include <vulkan/vulkan.h>

namespace leisure {

class VulkanRHIDevice;

class VulkanRHITimelineFence final
    : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHITimelineFence,
                              IRHITimelineFence> {
public:
    VulkanRHITimelineFence(VkDevice device, uint64_t initial_value);
    ~VulkanRHITimelineFence() override;

    uint64_t GetCompletedValue() const override;
    bool Wait(uint64_t value, uint64_t timeout = UINT64_MAX) override;
    bool IsValid() const { return semaphore_ != VK_NULL_HANDLE; }
    VkSemaphore NativeHandle() const { return semaphore_; }

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VkSemaphore semaphore_ = VK_NULL_HANDLE;
};

class VulkanRHICommandQueue final
    : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHICommandQueue,
                              IRHICommandQueue> {
public:
    VulkanRHICommandQueue(VulkanRHIDevice* device, VkQueue queue);

    RHIQueueType GetType() const override { return RHIQueueType::Graphics; }
    bool Submit(const RHISubmitInfo& submit_info) override;
    bool WaitIdle() override;
    bool SampleClock(RHIQueueClockSample& out) override;

private:
    bool BuildSubmitCommandInfos(
        const RHISubmitInfo& submit_info,
        std::vector<VkCommandBufferSubmitInfo>* command_infos) const;
    bool AppendFenceSemaphoreInfos(
        const std::vector<RHIFencePoint>& fences,
        std::vector<VkSemaphoreSubmitInfo>* infos) const;
    VkSubmitInfo2 BuildSubmitInfo2(
        const std::vector<VkCommandBufferSubmitInfo>& command_infos,
        const std::vector<VkSemaphoreSubmitInfo>& wait_infos,
        const std::vector<VkSemaphoreSubmitInfo>& signal_infos) const;
    VulkanRHIDevice* device_ = nullptr;
    VkQueue queue_ = VK_NULL_HANDLE;
};

} // namespace leisure
