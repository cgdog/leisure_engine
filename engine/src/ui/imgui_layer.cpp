#include "ui/imgui_layer.h"

#include "leisure/core/window.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/vulkan/vulkan_rhi_command_buffer.h"

#include <algorithm>
#include <cstdarg>
#include <memory>
#include <string>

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

void ImGuiLayer::SetNextWindowSize(float width, float height,
                                   GameUICondition condition) {
    const ImGuiCond imgui_condition =
        condition == GameUICondition::Always ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowSize(ImVec2(width, height), imgui_condition);
}

void ImGuiLayer::SetNextWindowPosition(
    float x, float y, GameUICondition condition) {
    const ImGuiCond imgui_condition =
        condition == GameUICondition::Always ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(x, y), imgui_condition);
}

float ImGuiLayer::GetDisplayWidth() const {
    return ImGui::GetIO().DisplaySize.x;
}

float ImGuiLayer::GetDisplayHeight() const {
    return ImGui::GetIO().DisplaySize.y;
}

bool ImGuiLayer::BeginWindow(std::string_view title) {
    const std::string title_string(title);
    return ImGui::Begin(title_string.c_str());
}

void ImGuiLayer::EndWindow() {
    ImGui::End();
}

void ImGuiLayer::Text(std::string_view text) {
    if (text.empty()) {
        ImGui::TextUnformatted("");
        return;
    }
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
}

void ImGuiLayer::TextFormat(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    ImGui::TextV(format, arguments);
    va_end(arguments);
}

void ImGuiLayer::Separator() {
    ImGui::Separator();
}

bool ImGuiLayer::Checkbox(std::string_view label, bool* value) {
    const std::string label_string(label);
    return ImGui::Checkbox(label_string.c_str(), value);
}

bool ImGuiLayer::SliderInt(std::string_view label, int* value,
                           int minimum, int maximum) {
    const std::string label_string(label);
    return ImGui::SliderInt(label_string.c_str(), value, minimum, maximum);
}

bool ImGuiLayer::SliderFloat(std::string_view label, float* value,
                             float minimum, float maximum,
                             std::string_view format) {
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::SliderFloat(label_string.c_str(), value, minimum, maximum,
                              format_string.c_str());
}

bool ImGuiLayer::SliderAngle(std::string_view label, float* radians,
                             float minimum_degrees, float maximum_degrees) {
    const std::string label_string(label);
    return ImGui::SliderAngle(label_string.c_str(), radians, minimum_degrees,
                              maximum_degrees);
}

bool ImGuiLayer::ColorEdit3(std::string_view label, glm::vec3* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit3(label_string.c_str(), &color->x);
}

bool ImGuiLayer::ColorEdit4(std::string_view label, glm::vec4* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit4(label_string.c_str(), &color->x);
}

bool ImGuiLayer::Combo(std::string_view label, int* selected_index,
                       std::span<const std::string_view> items) {
    if (!selected_index || items.empty()) {
        return false;
    }

    const bool has_valid_selection =
        *selected_index >= 0 &&
        static_cast<size_t>(*selected_index) < items.size();
    const std::string preview = has_valid_selection
                                    ? std::string(items[*selected_index])
                                    : std::string();
    const std::string label_string(label);
    bool changed = false;
    if (ImGui::BeginCombo(label_string.c_str(), preview.c_str())) {
        for (size_t i = 0; i < items.size(); ++i) {
            const bool selected = static_cast<int>(i) == *selected_index;
            const std::string item(items[i]);
            if (ImGui::Selectable(item.c_str(), selected)) {
                *selected_index = static_cast<int>(i);
                changed = true;
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool ImGuiLayer::Button(std::string_view label) {
    const std::string label_string(label);
    return ImGui::Button(label_string.c_str());
}

bool ImGuiLayer::WantsKeyboardCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureKeyboard;
}

bool ImGuiLayer::WantsMouseCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureMouse;
}

std::unique_ptr<GameUIBackend> CreateGameUIBackend() {
    return std::make_unique<ImGuiLayer>();
}

}  // namespace leisure
