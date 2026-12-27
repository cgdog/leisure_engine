#include "vulkan_rhi_sync.h"

#include "vulkan_rhi_command_buffer.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_object.h"
#include "vulkan_rhi_swapchain.h"

#include <leisure/core/logger.h>

#include <vector>

namespace leisure {

VulkanRHITimelineFence::VulkanRHITimelineFence(VkDevice device,
                                               uint64_t initial_value)
    : device_(device) {
    VkSemaphoreTypeCreateInfo type_info{};
    type_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    type_info.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    type_info.initialValue = initial_value;

    VkSemaphoreCreateInfo create_info{};
    create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    create_info.pNext = &type_info;
    if (device_ == VK_NULL_HANDLE ||
        vkCreateSemaphore(device_, &create_info, nullptr, &semaphore_) !=
            VK_SUCCESS) {
        LOG_ERROR("Failed to create Vulkan timeline fence");
        semaphore_ = VK_NULL_HANDLE;
    }
}

VulkanRHITimelineFence::~VulkanRHITimelineFence() {
    if (device_ != VK_NULL_HANDLE && semaphore_ != VK_NULL_HANDLE) {
        vkDestroySemaphore(device_, semaphore_, nullptr);
    }
}

uint64_t VulkanRHITimelineFence::GetCompletedValue() const {
    uint64_t value = 0;
    if (device_ == VK_NULL_HANDLE || semaphore_ == VK_NULL_HANDLE ||
        vkGetSemaphoreCounterValue(device_, semaphore_, &value) != VK_SUCCESS) {
        return 0;
    }
    return value;
}

bool VulkanRHITimelineFence::Wait(uint64_t value, uint64_t timeout) {
    if (device_ == VK_NULL_HANDLE || semaphore_ == VK_NULL_HANDLE) {
        return false;
    }
    VkSemaphoreWaitInfo wait_info{};
    wait_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    wait_info.semaphoreCount = 1;
    wait_info.pSemaphores = &semaphore_;
    wait_info.pValues = &value;
    return vkWaitSemaphores(device_, &wait_info, timeout) == VK_SUCCESS;
}

VulkanRHICommandQueue::VulkanRHICommandQueue(VulkanRHIDevice* device,
                                             VkQueue queue)
    : device_(device), queue_(queue) {}

bool VulkanRHICommandQueue::BuildSubmitCommandInfos(
    const RHISubmitInfo& submit_info,
    std::vector<VkCommandBufferSubmitInfo>* command_infos) const {
    command_infos->reserve(submit_info.command_buffers.size());
    for (IRHICommandBuffer* command_buffer : submit_info.command_buffers) {
        auto* vulkan_command_buffer =
            AsVulkan<VulkanRHICommandBuffer>(command_buffer);
        if (!vulkan_command_buffer ||
            vulkan_command_buffer->GetLevel() !=
                RHICommandBufferLevel::Primary ||
            vulkan_command_buffer->NativeHandle() == VK_NULL_HANDLE) {
            return false;
        }
        VkCommandBufferSubmitInfo command_info{};
        command_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        command_info.commandBuffer = vulkan_command_buffer->NativeHandle();
        command_infos->push_back(command_info);
    }

    return true;
}

bool VulkanRHICommandQueue::AppendFenceSemaphoreInfos(
    const std::vector<RHIFencePoint>& fences,
    std::vector<VkSemaphoreSubmitInfo>* infos) const {
    infos->reserve(fences.size() + 1);
    for (const RHIFencePoint& point : fences) {
        auto* fence = AsVulkan<VulkanRHITimelineFence>(point.fence);
        if (!fence || !fence->IsValid()) {
            return false;
        }
        VkSemaphoreSubmitInfo wait_info{};
        wait_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        wait_info.semaphore = fence->NativeHandle();
        wait_info.value = point.value;
        wait_info.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        infos->push_back(wait_info);
    }

    return true;
}

VkSubmitInfo2 VulkanRHICommandQueue::BuildSubmitInfo2(
    const std::vector<VkCommandBufferSubmitInfo>& command_infos,
    const std::vector<VkSemaphoreSubmitInfo>& wait_infos,
    const std::vector<VkSemaphoreSubmitInfo>& signal_infos) const {
    VkSubmitInfo2 submit_info_vk{};
    submit_info_vk.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit_info_vk.waitSemaphoreInfoCount =
        static_cast<uint32_t>(wait_infos.size());
    submit_info_vk.pWaitSemaphoreInfos = wait_infos.data();
    submit_info_vk.commandBufferInfoCount =
        static_cast<uint32_t>(command_infos.size());
    submit_info_vk.pCommandBufferInfos = command_infos.data();
    submit_info_vk.signalSemaphoreInfoCount =
        static_cast<uint32_t>(signal_infos.size());
    submit_info_vk.pSignalSemaphoreInfos = signal_infos.data();

    return submit_info_vk;
}

bool VulkanRHICommandQueue::Submit(const RHISubmitInfo& submit_info) {
    if (!device_ || queue_ == VK_NULL_HANDLE ||
        submit_info.command_buffers.empty()) {
        return false;
    }

    std::vector<VkCommandBufferSubmitInfo> command_infos;
    if (!BuildSubmitCommandInfos(submit_info, &command_infos)) {
        return false;
    }

    std::vector<VkSemaphoreSubmitInfo> wait_infos;
    if (!AppendFenceSemaphoreInfos(submit_info.wait_fences, &wait_infos)) {
        return false;
    }

    std::vector<VkSemaphoreSubmitInfo> signal_infos;
    if (!AppendFenceSemaphoreInfos(submit_info.signal_fences, &signal_infos)) {
        return false;
    }

    VulkanRHIPresentToken* present_token = nullptr;
    if (submit_info.present_token) {
        present_token = AsVulkan<VulkanRHIPresentToken>(
            submit_info.present_token);
        if (!present_token || present_token->submitted_) {
            return false;
        }
        VkSemaphoreSubmitInfo acquire_wait{};
        acquire_wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        acquire_wait.semaphore = present_token->AcquireSemaphore();
        // The acquired image can first be touched by a layout transition or
        // transfer, before color output. Cover every possible first use.
        acquire_wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        wait_infos.push_back(acquire_wait);

        VkSemaphoreSubmitInfo render_signal{};
        render_signal.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        render_signal.semaphore = present_token->RenderFinishedSemaphore();
        render_signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        signal_infos.push_back(render_signal);
    }

    VkSubmitInfo2 submit_info_vk =
        BuildSubmitInfo2(command_infos, wait_infos, signal_infos);
    if (device_->SubmitGraphics(submit_info_vk) != VK_SUCCESS) {
        LOG_ERROR("Failed to submit Vulkan command buffers");
        return false;
    }
    if (present_token) {
        present_token->submitted_ = true;
    }
    return true;
}

bool VulkanRHICommandQueue::SampleClock(RHIQueueClockSample& out) {
    return device_ && device_->SampleGraphicsClock(out);
}

bool VulkanRHICommandQueue::WaitIdle() {
    return device_ && queue_ != VK_NULL_HANDLE &&
           device_->WaitGraphicsQueueIdle() == VK_SUCCESS;
}

} // namespace leisure
