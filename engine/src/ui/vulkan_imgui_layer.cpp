#include "ui/imgui_layer.h"

#include "leisure/core/window.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/vulkan/vulkan_rhi_command_buffer.h"
#include "rhi/backend/vulkan/vulkan_rhi_device.h"
#include "rhi/backend/vulkan/vulkan_rhi_format.h"
#include "rhi/backend/vulkan/vulkan_rhi_object.h"
#include "rhi/backend/vulkan/vulkan_rhi_texture.h"

#include <algorithm>
#include <memory>
#include <unordered_map>

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>
#include <leisure/core/logger.h>
#include <vulkan/vulkan.h>

namespace leisure {
namespace {

void CheckVkResult(VkResult result) {
    if (result != VK_SUCCESS) {
        LOG_ERROR("ImGui Vulkan error: {}", static_cast<int>(result));
    }
}

class VulkanImGuiLayer final : public ImGuiLayer {
public:
    bool Initialize(IWindow* window, IRHIDevice* device, IRHISwapchain* swapchain,
                    const std::vector<std::string>& font_paths) override;
    void Shutdown() override;
    void BeginFrame() override;
    void Render(IRHICommandBuffer* command_buffer) override;
    void OnSwapchainRecreated(IRHISwapchain* swapchain) override;

private:
    struct TextureBinding {
        ImTextureID texture_id = ImTextureID_Invalid;
        VkImageView image_view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
    };

    ImTextureID ResolveImageTexture(
        TextureHandle texture, const TextureBindingInfo& binding_info) override;
    std::unordered_map<TextureHandle, TextureBinding> image_textures_;
};

bool VulkanImGuiLayer::Initialize(IWindow* window, IRHIDevice* device,
                                  IRHISwapchain* swapchain,
                                  const std::vector<std::string>& font_paths) {
    if (!window || !device || !swapchain) {
        return false;
    }
    auto* vulkan_device = AsVulkan<VulkanRHIDevice>(device);
    if (!vulkan_device) {
        return false;
    }

    CreateContext(font_paths);

    const WindowNativeHandle native_window = window->GetNativeHandle();
    if (native_window.type != WindowNativeHandleType::GLFW ||
        !native_window.handle) {
        ImGui::DestroyContext();
        return false;
    }
    auto* glfw_window = static_cast<GLFWwindow*>(native_window.handle);
    if (!ImGui_ImplGlfw_InitForVulkan(glfw_window, true)) {
        ImGui::DestroyContext();
        return false;
    }

    VkFormat color_format = ToVulkanFormat(swapchain->GetColorFormat());
    VkPipelineRenderingCreateInfo rendering_info{};
    rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering_info.colorAttachmentCount = 1;
    rendering_info.pColorAttachmentFormats = &color_format;
    rendering_info.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    ImGui_ImplVulkan_InitInfo init_info{};
    init_info.ApiVersion = VK_API_VERSION_1_3;
    init_info.Instance = vulkan_device->NativeInstance();
    init_info.PhysicalDevice = vulkan_device->NativePhysicalDevice();
    init_info.Device = vulkan_device->NativeDevice();
    init_info.QueueFamily = vulkan_device->NativeGraphicsQueueFamilyIndex();
    init_info.Queue = vulkan_device->NativeGraphicsQueue();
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

void VulkanImGuiLayer::Shutdown() {
    if (!initialized_) {
        return;
    }
    for (const auto& [handle, binding] : image_textures_) {
        (void)handle;
        if (binding.texture_id != ImTextureID_Invalid) {
            ImGui_ImplVulkan_RemoveTexture((VkDescriptorSet)binding.texture_id);
        }
    }
    image_textures_.clear();
    frame_texture_reads_.clear();
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    initialized_ = false;
}

void VulkanImGuiLayer::BeginFrame() {
    if (!initialized_) {
        return;
    }
    frame_texture_reads_.clear();
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void VulkanImGuiLayer::Render(IRHICommandBuffer* command_buffer) {
    if (!initialized_ || !command_buffer) {
        return;
    }
    auto* vk_command_buffer = AsVulkan<VulkanRHICommandBuffer>(command_buffer);
    if (!vk_command_buffer) {
        return;
    }
    ImGui_ImplVulkan_RenderDrawData(GetDrawData(),
                                    vk_command_buffer->NativeHandle());
}

void VulkanImGuiLayer::OnSwapchainRecreated(IRHISwapchain* swapchain) {
    if (initialized_ && swapchain) {
        ImGui_ImplVulkan_SetMinImageCount(std::max(2u, swapchain->GetImageCount()));
    }
}

ImTextureID VulkanImGuiLayer::ResolveImageTexture(
    TextureHandle texture, const TextureBindingInfo& binding_info) {
    auto* vulkan_texture = AsVulkan<VulkanRHITexture>(binding_info.texture);
    VkImageView native_image_view = vulkan_texture && vulkan_texture->IsValid()
                                        ? vulkan_texture->NativeImageView()
                                        : VK_NULL_HANDLE;
    auto* vulkan_sampler = AsVulkan<VulkanRHISampler>(binding_info.sampler);
    VkSampler native_sampler = vulkan_sampler && vulkan_sampler->IsValid()
                                   ? vulkan_sampler->NativeSampler()
                                   : VK_NULL_HANDLE;
    if (native_image_view == VK_NULL_HANDLE || native_sampler == VK_NULL_HANDLE) {
        return ImTextureID_Invalid;
    }

    TextureBinding& binding = image_textures_[texture];
    if (binding.texture_id != ImTextureID_Invalid &&
        binding.image_view == native_image_view && binding.sampler == native_sampler) {
        return binding.texture_id;
    }

    if (binding.texture_id != ImTextureID_Invalid) {
        ImGui_ImplVulkan_RemoveTexture((VkDescriptorSet)binding.texture_id);
    }

    VkDescriptorSet descriptor =
        ImGui_ImplVulkan_AddTexture(native_sampler, native_image_view,
                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    binding.texture_id = (ImTextureID)descriptor;
    binding.image_view = native_image_view;
    binding.sampler = native_sampler;
    return binding.texture_id;
}

}  // namespace

std::unique_ptr<ToolUIBackend> CreateVulkanToolUIBackend() {
    return std::make_unique<VulkanImGuiLayer>();
}

}  // namespace leisure
