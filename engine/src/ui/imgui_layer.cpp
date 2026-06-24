#include "ui/imgui_layer.h"

#include "leisure/core/window.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/vulkan/vulkan_rhi_command_buffer.h"

#include <algorithm>

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>

namespace leisure {
namespace {

void CheckVkResult(VkResult result) {
    if (result != VK_SUCCESS) {
        SPDLOG_ERROR("ImGui Vulkan error: {}", static_cast<int>(result));
    }
}

}  // namespace

bool ImGuiLayer::Initialize(IWindow* window, IRHIDevice* device,
                            IRHISwapchain* swapchain) {
    if (!window || !device || !swapchain) return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();

    auto* glfw_window = static_cast<GLFWwindow*>(window->GetNativeWindow());
    if (!ImGui_ImplGlfw_InitForVulkan(glfw_window, true)) {
        ImGui::DestroyContext();
        return false;
    }

    VkFormat color_format = static_cast<VkFormat>(swapchain->GetColorFormat());
    VkPipelineRenderingCreateInfo rendering_info{};
    rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering_info.colorAttachmentCount = 1;
    rendering_info.pColorAttachmentFormats = &color_format;
    rendering_info.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    ImGui_ImplVulkan_InitInfo init_info{};
    init_info.ApiVersion = VK_API_VERSION_1_3;
    init_info.Instance = static_cast<VkInstance>(device->GetNativeInstance());
    init_info.PhysicalDevice =
        static_cast<VkPhysicalDevice>(device->GetNativePhysicalDevice());
    init_info.Device = static_cast<VkDevice>(device->GetNativeDevice());
    init_info.QueueFamily = device->GetGraphicsQueueFamilyIndex();
    init_info.Queue = static_cast<VkQueue>(device->GetNativeGraphicsQueue());
    init_info.DescriptorPoolSize = 64;
    init_info.MinImageCount = std::max(2u, swapchain->GetImageCount());
    init_info.ImageCount = swapchain->GetImageCount();
    init_info.UseDynamicRendering = true;
    init_info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    init_info.PipelineInfoMain.PipelineRenderingCreateInfo = rendering_info;
    init_info.CheckVkResultFn = CheckVkResult;
    if (!ImGui_ImplVulkan_Init(&init_info)) {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    initialized_ = true;
    return true;
}

void ImGuiLayer::Shutdown() {
    if (!initialized_) return;
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    initialized_ = false;
}

void ImGuiLayer::BeginFrame() {
    if (!initialized_) return;
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void ImGuiLayer::EndFrame() {
    if (initialized_) ImGui::Render();
}

void ImGuiLayer::Render(IRHICommandBuffer* command_buffer) {
    if (!initialized_ || !command_buffer) return;
    auto* vk_command_buffer =
        dynamic_cast<VulkanRHICommandBuffer*>(command_buffer);
    if (!vk_command_buffer) return;
    ImGui_ImplVulkan_RenderDrawData(
        ImGui::GetDrawData(), vk_command_buffer->NativeHandle());
}

void ImGuiLayer::OnSwapchainRecreated(IRHISwapchain* swapchain) {
    if (initialized_ && swapchain) {
        ImGui_ImplVulkan_SetMinImageCount(
            std::max(2u, swapchain->GetImageCount()));
    }
}

}  // namespace leisure
