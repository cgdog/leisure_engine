#include "ui/imgui_layer.h"

#include "leisure/core/performance_stats.h"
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
#include <cstdarg>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <leisure/core/logger.h>
#include <misc/cpp/imgui_stdlib.h>
#include <vulkan/vulkan.h>

namespace leisure {
namespace {

void CheckVkResult(VkResult result) {
    if (result != VK_SUCCESS) {
        LOG_ERROR("ImGui Vulkan error: {}", static_cast<int>(result));
    }
}

std::vector<std::filesystem::path> DefaultUIFontCandidates() {
    return {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
    };
}

        std::filesystem::path
        ResolveUIFontPath(const std::vector<std::string>& configured_paths) {
    std::vector<std::filesystem::path> candidates;
    for (const std::string& path : configured_paths) {
        if (!path.empty()) {
            candidates.emplace_back(std::u8string(path.begin(), path.end()));
        }
    }
    const auto defaults = DefaultUIFontCandidates();
    candidates.insert(candidates.end(), defaults.begin(), defaults.end());

    for (const std::filesystem::path& candidate : candidates) {
        std::error_code error;
        if (std::filesystem::exists(candidate, error) &&
            std::filesystem::is_regular_file(candidate, error)) {
            return candidate;
        }
    }
    return {};
}

void LoadUIFont(ImGuiIO& io, const std::vector<std::string>& font_paths) {
    const std::filesystem::path font_path = ResolveUIFontPath(font_paths);
    if (font_path.empty()) {
        io.Fonts->AddFontDefault();
                LOG_WARN("ToolUI did not find a CJK-capable UI font; "
            "falling back to Dear ImGui default font");
        return;
    }

    const auto path_utf8 = font_path.u8string();
    const std::string font_name(path_utf8.begin(), path_utf8.end());
    ImFont* font = io.Fonts->AddFontFromFileTTF(font_name.c_str(), 16.0f);
    if (!font) {
        io.Fonts->AddFontDefault();
                LOG_WARN("Failed to load ToolUI font '{}'; "
            "falling back to Dear ImGui default font",
            font_name);
        return;
    }
    LOG_INFO("ToolUI font loaded: {}", font_name);
}

        void CountImGuiDraws(const ImDrawData* draw_data, uint64_t* draw_calls,
    uint64_t* triangles) {
    if (!draw_data || !draw_calls || !triangles) {
        return;
    }
    for (int list_index = 0; list_index < draw_data->CmdListsCount;
         ++list_index) {
        const ImDrawList* command_list = draw_data->CmdLists[list_index];
        if (!command_list) {
            continue;
        }
        for (const ImDrawCmd& command : command_list->CmdBuffer) {
            if (command.UserCallback || command.ElemCount == 0) {
                continue;
            }
            ++(*draw_calls);
            *triangles += static_cast<uint64_t>(command.ElemCount / 3);
        }
    }
}

ImGuiMouseButton ToImGuiMouseButton(MouseButton button) {
    const int button_index = static_cast<int>(button);
    if (button_index >= 0 && button_index < ImGuiMouseButton_COUNT) {
        return button_index;
    }
    return ImGuiMouseButton_Left;
}

}  // namespace

bool ImGuiLayer::Initialize(IWindow* window, IRHIDevice* device,
                            IRHISwapchain* swapchain,
                            const std::vector<std::string>& font_paths) {
        if (!window || !device || !swapchain)
            return false;
        auto* vulkan_device = AsVulkan<VulkanRHIDevice>(device);
        if (!vulkan_device) {
            return false;
        }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    LoadUIFont(io, font_paths);
    ImGui::StyleColorsDark();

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

void ImGuiLayer::Shutdown() {
        if (!initialized_)
            return;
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

void ImGuiLayer::BeginFrame() {
        if (!initialized_)
            return;
    frame_texture_reads_.clear();
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void ImGuiLayer::EndFrame() {
        if (initialized_)
            ImGui::Render();
}

void ImGuiLayer::Render(IRHICommandBuffer* command_buffer) {
        if (!initialized_ || !command_buffer)
            return;
    auto* vk_command_buffer =
        AsVulkan<VulkanRHICommandBuffer>(command_buffer);
        if (!vk_command_buffer)
            return;
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (performance_stats_) {
        uint64_t draw_calls = 0;
        uint64_t triangles = 0;
        CountImGuiDraws(draw_data, &draw_calls, &triangles);
            performance_stats_->RecordDrawCalls(draw_calls, triangles,
                                                PerformanceDrawCategory::UI);
    }
        ImGui_ImplVulkan_RenderDrawData(draw_data,
                                        vk_command_buffer->NativeHandle());
}

void ImGuiLayer::OnSwapchainRecreated(IRHISwapchain* swapchain) {
    if (initialized_ && swapchain) {
        ImGui_ImplVulkan_SetMinImageCount(
            std::max(2u, swapchain->GetImageCount()));
    }
}

void ImGuiLayer::SetNextWindowSize(float width, float height,
                                   ToolUICondition condition) {
        const ImGuiCond imgui_condition = condition == ToolUICondition::Always
                                              ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowSize(ImVec2(width, height), imgui_condition);
}

    void ImGuiLayer::SetNextWindowPosition(float x, float y,
                                           ToolUICondition condition) {
        const ImGuiCond imgui_condition = condition == ToolUICondition::Always
                                              ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(x, y), imgui_condition);
}

float ImGuiLayer::GetDisplayWidth() const {
    return ImGui::GetIO().DisplaySize.x;
}

float ImGuiLayer::GetDisplayHeight() const {
    return ImGui::GetIO().DisplaySize.y;
}

float ImGuiLayer::GetContentRegionAvailableWidth() const {
    return ImGui::GetContentRegionAvail().x;
}

float ImGuiLayer::GetContentRegionAvailableHeight() const {
    return ImGui::GetContentRegionAvail().y;
}

bool ImGuiLayer::BeginWindow(std::string_view title) {
    const std::string title_string(title);
    return ImGui::Begin(title_string.c_str());
}

void ImGuiLayer::EndWindow() {
    ImGui::End();
}

bool ImGuiLayer::IsWindowFocused() const {
    return initialized_ && ImGui::IsWindowFocused();
}

bool ImGuiLayer::BeginMainMenuBar() {
    return ImGui::BeginMainMenuBar();
}

void ImGuiLayer::EndMainMenuBar() {
    ImGui::EndMainMenuBar();
}

bool ImGuiLayer::BeginMenu(std::string_view label, bool enabled) {
    const std::string label_string(label);
    return ImGui::BeginMenu(label_string.c_str(), enabled);
}

void ImGuiLayer::EndMenu() {
    ImGui::EndMenu();
}

bool ImGuiLayer::MenuItem(std::string_view label, std::string_view shortcut,
                          bool selected, bool enabled) {
    const std::string label_string(label);
    const std::string shortcut_string(shortcut);
    return ImGui::MenuItem(label_string.c_str(), shortcut_string.c_str(),
                           selected, enabled);
}

bool ImGuiLayer::BeginPopupContextItem(std::string_view popup_id) {
    const std::string id_string(popup_id);
    return initialized_ && ImGui::BeginPopupContextItem(
        popup_id.empty() ? nullptr : id_string.c_str());
}

bool ImGuiLayer::BeginPopupContextWindow(std::string_view popup_id) {
    const std::string id_string(popup_id);
    return initialized_ && ImGui::BeginPopupContextWindow(
        popup_id.empty() ? nullptr : id_string.c_str());
}

void ImGuiLayer::OpenPopup(std::string_view popup_id) {
    if (!initialized_ || popup_id.empty()) {
        return;
    }

    const std::string id_string(popup_id);
    ImGui::OpenPopup(id_string.c_str());
}

bool ImGuiLayer::BeginPopupModal(std::string_view popup_id) {
    if (!initialized_ || popup_id.empty()) {
        return false;
    }

    const std::string id_string(popup_id);
        return ImGui::BeginPopupModal(id_string.c_str(), nullptr,
                                      ImGuiWindowFlags_AlwaysAutoResize);
}

void ImGuiLayer::CloseCurrentPopup() {
    if (!initialized_) {
        return;
    }

    ImGui::CloseCurrentPopup();
}

void ImGuiLayer::EndPopup() {
    ImGui::EndPopup();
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

void ImGuiLayer::SameLine() {
    ImGui::SameLine();
}

void ImGuiLayer::BeginDisabled(bool disabled) {
    ImGui::BeginDisabled(disabled);
}

void ImGuiLayer::EndDisabled() {
    ImGui::EndDisabled();
}

void ImGuiLayer::SetItemTooltip(std::string_view text) {
    const std::string text_string(text);
    ImGui::SetItemTooltip("%s", text_string.c_str());
}

bool ImGuiLayer::Checkbox(std::string_view label, bool* value) {
    const std::string label_string(label);
    return ImGui::Checkbox(label_string.c_str(), value);
}

bool ImGuiLayer::InputText(std::string_view label, std::string* value) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::InputText(label_string.c_str(), value);
}

    bool ImGuiLayer::InputFloat(std::string_view label, float* value, float step,
                                float step_fast, std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::InputFloat(label_string.c_str(), value, step, step_fast,
                             format_string.c_str());
}

bool ImGuiLayer::InputFloat3(std::string_view label, Vec3* value,
                             std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::InputFloat3(label_string.c_str(), &value->x,
                              format_string.c_str());
}

    bool ImGuiLayer::DragFloat(std::string_view label, float* value, float speed,
                               float minimum, float maximum,
                           std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::DragFloat(label_string.c_str(), value, speed, minimum,
                            maximum, format_string.c_str());
}

    bool ImGuiLayer::DragFloat3(std::string_view label, Vec3* value, float speed,
                                float minimum, float maximum,
                            std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::DragFloat3(label_string.c_str(), &value->x, speed, minimum,
                             maximum, format_string.c_str());
}

    bool ImGuiLayer::InputInt(std::string_view label, int* value, int step,
                              int step_fast) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::InputInt(label_string.c_str(), value, step, step_fast);
}

    bool ImGuiLayer::SliderInt(std::string_view label, int* value, int minimum,
                               int maximum) {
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

bool ImGuiLayer::ColorEdit3(std::string_view label, Vec3* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit3(label_string.c_str(), &color->x);
}

bool ImGuiLayer::ColorEdit4(std::string_view label, Vec4* color) {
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

bool ImGuiLayer::Selectable(std::string_view label, bool selected) {
    const std::string label_string(label);
    return ImGui::Selectable(label_string.c_str(), selected);
}

    bool ImGuiLayer::CollapsingHeader(std::string_view label, bool default_open) {
    const std::string label_string(label);
    const ImGuiTreeNodeFlags flags =
        default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    return ImGui::CollapsingHeader(label_string.c_str(), flags);
}

bool ImGuiLayer::TreeNode(std::string_view label, bool default_open) {
    const std::string label_string(label);
    const ImGuiTreeNodeFlags flags =
        default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    return ImGui::TreeNodeEx(label_string.c_str(), flags);
}

void ImGuiLayer::TreePop() {
    ImGui::TreePop();
}

    bool ImGuiLayer::BeginChild(std::string_view child_id, float width,
                                float height, bool border) {
    if (!initialized_) {
        return false;
    }

    const std::string id_string(child_id);
        return ImGui::BeginChild(id_string.c_str(), ImVec2(width, height),
                                 border ? ImGuiChildFlags_Borders
                                        : ImGuiChildFlags_None);
}

void ImGuiLayer::EndChild() {
    ImGui::EndChild();
}

bool ImGuiLayer::BeginTable(std::string_view table_id, int column_count) {
    if (!initialized_ || column_count <= 0) {
        return false;
    }

    const std::string id_string(table_id);
        return ImGui::BeginTable(id_string.c_str(), column_count,
                                 ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_Resizable);
}

void ImGuiLayer::TableSetupColumn(std::string_view label) {
    const std::string label_string(label);
    ImGui::TableSetupColumn(label_string.c_str());
}

void ImGuiLayer::TableHeadersRow() {
    ImGui::TableHeadersRow();
}

void ImGuiLayer::TableNextRow() {
    ImGui::TableNextRow();
}

bool ImGuiLayer::TableNextColumn() {
    return ImGui::TableNextColumn();
}

void ImGuiLayer::EndTable() {
    ImGui::EndTable();
}

bool ImGuiLayer::Image(TextureHandle texture, float width, float height,
                       std::string_view item_id) {
    if (!renderer_ || texture == INVALID_TEXTURE || width <= 0.0f ||
        height <= 0.0f) {
        return false;
    }

    TextureBindingInfo binding_info;
    if (!renderer_->GetTextureBinding(texture, &binding_info) ||
        !binding_info.texture || !binding_info.sampler ||
        binding_info.depth) {
        return false;
    }

    const ImTextureID texture_id = ResolveImageTexture(texture);
    if (texture_id == ImTextureID_Invalid) {
        return false;
    }

    RecordFrameTextureRead(texture);
    const ImTextureRef texture_ref(texture_id);
    const TextureSamplingRegion& region = binding_info.sampling_region;
    const ImVec2 uv_min(region.u_offset, region.v_offset);
    const ImVec2 uv_max(region.u_offset + region.u_scale,
                       region.v_offset + region.v_scale);
    if (item_id.empty()) {
        ImGui::Image(texture_ref, ImVec2(width, height), uv_min, uv_max);
        return true;
    }

    const std::string id_string(item_id);
        ImGui::InvisibleButton(id_string.c_str(), ImVec2(width, height),
        ImGuiButtonFlags_MouseButtonLeft |
            ImGuiButtonFlags_MouseButtonRight |
            ImGuiButtonFlags_MouseButtonMiddle);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddImage(
        texture_ref, min, max, uv_min, uv_max);
    return true;
}

    bool ImGuiLayer::Canvas(std::string_view item_id, float width, float height) {
        if (!initialized_ || item_id.empty() || width <= 0.0f || height <= 0.0f) {
        return false;
    }

    const std::string id_string(item_id);
        ImGui::InvisibleButton(id_string.c_str(), ImVec2(width, height),
        ImGuiButtonFlags_MouseButtonLeft |
            ImGuiButtonFlags_MouseButtonRight |
            ImGuiButtonFlags_MouseButtonMiddle);
    return true;
}

    void ImGuiLayer::DrawLine(const Vec2& from, const Vec2& to, const Vec4& color,
                              float thickness) {
    if (!initialized_) {
        return;
    }
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(from.x, from.y), ImVec2(to.x, to.y),
        ImGui::ColorConvertFloat4ToU32(
            ImVec4(color.x, color.y, color.z, color.w)),
        std::max(1.0f, thickness));
}

void ImGuiLayer::DrawCircleFilled(const Vec2& center, float radius,
                                  const Vec4& color) {
    if (!initialized_ || radius <= 0.0f) {
        return;
    }
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(center.x, center.y), radius,
        ImGui::ColorConvertFloat4ToU32(
            ImVec4(color.x, color.y, color.z, color.w)));
}

bool ImGuiLayer::IsItemHovered() const {
    return initialized_ && ImGui::IsItemHovered();
}

bool ImGuiLayer::IsItemActive() const {
    return initialized_ && ImGui::IsItemActive();
}

bool ImGuiLayer::IsItemClicked(MouseButton button) const {
    return initialized_ && ImGui::IsItemClicked(ToImGuiMouseButton(button));
}

Vec2 ImGuiLayer::GetItemRectMin() const {
    const ImVec2 min = ImGui::GetItemRectMin();
    return Vec2(min.x, min.y);
}

Vec2 ImGuiLayer::GetItemRectMax() const {
    const ImVec2 max = ImGui::GetItemRectMax();
    return Vec2(max.x, max.y);
}

Vec2 ImGuiLayer::GetMousePosition() const {
    const ImVec2 position = ImGui::GetMousePos();
    return Vec2(position.x, position.y);
}

bool ImGuiLayer::BeginDragDropSource(std::string_view payload_type,
                                     std::string_view payload) {
    if (!initialized_ || !ImGui::BeginDragDropSource()) {
        return false;
    }

    const std::string type_string(payload_type);
    const std::string payload_string(payload);
    ImGui::SetDragDropPayload(type_string.c_str(), payload_string.data(),
                              payload_string.size());
    return true;
}

void ImGuiLayer::EndDragDropSource() {
    ImGui::EndDragDropSource();
}

bool ImGuiLayer::BeginDragDropTarget() {
    return initialized_ && ImGui::BeginDragDropTarget();
}

bool ImGuiLayer::BeginWindowDragDropTarget() {
    if (!initialized_) {
        return false;
    }

    ImGuiWindow* window = ImGui::GetCurrentWindowRead();
    if (!window || window->SkipItems) {
        return false;
    }
    return ImGui::BeginDragDropTargetCustom(window->InnerRect, window->ID);
}

bool ImGuiLayer::AcceptDragDropPayload(std::string_view payload_type,
                                       std::string* payload) {
    if (!payload) {
        return false;
    }

    const std::string type_string(payload_type);
    const ImGuiPayload* accepted_payload =
        ImGui::AcceptDragDropPayload(type_string.c_str());
    if (!accepted_payload) {
        return false;
    }

    payload->assign(static_cast<const char*>(accepted_payload->Data),
                    static_cast<size_t>(accepted_payload->DataSize));
    return true;
}

void ImGuiLayer::EndDragDropTarget() {
    ImGui::EndDragDropTarget();
}

ImTextureID ImGuiLayer::ResolveImageTexture(TextureHandle texture) {
    if (!renderer_) {
        return ImTextureID_Invalid;
    }

    TextureBindingInfo binding_info;
    if (!renderer_->GetTextureBinding(texture, &binding_info) ||
            !binding_info.texture || !binding_info.sampler || binding_info.depth) {
        return ImTextureID_Invalid;
    }

        auto* vulkan_texture =
            AsVulkan<VulkanRHITexture>(binding_info.texture);
        VkImageView native_image_view = vulkan_texture && vulkan_texture->IsValid()
                                            ? vulkan_texture->NativeImageView()
                                            : VK_NULL_HANDLE;
        void* image_view = reinterpret_cast<void*>(native_image_view);
        auto* vulkan_sampler =
            AsVulkan<VulkanRHISampler>(binding_info.sampler);
        VkSampler native_sampler = vulkan_sampler && vulkan_sampler->IsValid()
                                       ? vulkan_sampler->NativeSampler()
                                       : VK_NULL_HANDLE;
        void* sampler_key = reinterpret_cast<void*>(native_sampler);
        if (native_image_view == VK_NULL_HANDLE ||
            native_sampler == VK_NULL_HANDLE) {
        return ImTextureID_Invalid;
    }

    TextureBinding& binding = image_textures_[texture];
    if (binding.texture_id != ImTextureID_Invalid &&
            binding.image_view == image_view && binding.sampler == sampler_key) {
        return binding.texture_id;
    }

    if (binding.texture_id != ImTextureID_Invalid) {
        ImGui_ImplVulkan_RemoveTexture((VkDescriptorSet)binding.texture_id);
    }

        VkDescriptorSet descriptor =
            ImGui_ImplVulkan_AddTexture(native_sampler, native_image_view,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    binding.texture_id = (ImTextureID)descriptor;
    binding.image_view = image_view;
        binding.sampler = sampler_key;
    return binding.texture_id;
}

void ImGuiLayer::RecordFrameTextureRead(TextureHandle texture) {
    if (std::find(frame_texture_reads_.begin(), frame_texture_reads_.end(),
                  texture) == frame_texture_reads_.end()) {
        frame_texture_reads_.push_back(texture);
    }
}

bool ImGuiLayer::WantsKeyboardCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureKeyboard;
}

bool ImGuiLayer::WantsMouseCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureMouse;
}

std::unique_ptr<ToolUIBackend> CreateVulkanToolUIBackend() {
    return std::make_unique<ImGuiLayer>();
}

}  // namespace leisure
