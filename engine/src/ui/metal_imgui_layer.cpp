#include "ui/tool_ui_backend.h"

#include "leisure/core/performance_stats.h"
#include "leisure/core/window.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/metal/metal_rhi_backend.h"

#include <leisure/core/logger.h>

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_metal.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {
namespace {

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

class MetalImGuiLayer final : public ToolUIBackend {
public:
    bool Initialize(IWindow* window, IRHIDevice* device,
                    IRHISwapchain* swapchain,
                    const std::vector<std::string>& font_paths) override;
    void Shutdown() override;
    void BeginFrame() override;
    void EndFrame() override;
    void Render(IRHICommandBuffer* command_buffer) override;
    void SetPerformanceStats(PerformanceStats* stats) override {
        performance_stats_ = stats;
    }
    void SetRenderer(IRenderer* renderer) override {
        renderer_ = renderer;
    }
    std::span<const TextureHandle> GetFrameTextureReads() const override {
        return frame_texture_reads_;
    }
    void OnSwapchainRecreated(IRHISwapchain* swapchain) override {
        swapchain_ = swapchain;
    }

    void SetNextWindowSize(
        float width, float height,
        ToolUICondition condition = ToolUICondition::FirstUse) override;
    void SetNextWindowPosition(
        float x, float y,
        ToolUICondition condition = ToolUICondition::FirstUse) override;
    float GetDisplayWidth() const override;
    float GetDisplayHeight() const override;
    float GetContentRegionAvailableWidth() const override;
    float GetContentRegionAvailableHeight() const override;
    bool BeginWindow(std::string_view title) override;
    void EndWindow() override;
    bool IsWindowFocused() const override;
    void ClearWindowFocus() override {
        if (initialized_) ImGui::SetWindowFocus(nullptr);
    }
    bool BeginMainMenuBar() override;
    void EndMainMenuBar() override;
    bool BeginMenu(std::string_view label, bool enabled = true) override;
    void EndMenu() override;
    bool MenuItem(std::string_view label, std::string_view shortcut = {},
                  bool selected = false, bool enabled = true) override;
    bool BeginPopupContextItem(std::string_view popup_id = {}) override;
    bool BeginPopupContextWindow(std::string_view popup_id = {}) override;
    void OpenPopup(std::string_view popup_id) override;
    bool BeginPopupModal(std::string_view popup_id) override;
    void CloseCurrentPopup() override;
    void EndPopup() override;
    void Text(std::string_view text) override;
    void TextFormat(const char* format, ...) override;
    void Separator() override;
    void SameLine() override;
    void BeginDisabled(bool disabled = true) override;
    void EndDisabled() override;
    void SetItemTooltip(std::string_view text) override;
    bool Checkbox(std::string_view label, bool* value) override;
    bool InputText(std::string_view label, std::string* value) override;
            bool InputFloat(std::string_view label, float* value, float step = 0.0f,
                            float step_fast = 0.0f,
                    std::string_view format = "%.3f") override;
    bool InputFloat3(std::string_view label, Vec3* value,
                     std::string_view format = "%.3f") override;
            bool DragFloat(std::string_view label, float* value, float speed = 1.0f,
                           float minimum = 0.0f, float maximum = 0.0f,
                   std::string_view format = "%.3f") override;
            bool DragFloat3(std::string_view label, Vec3* value, float speed = 1.0f,
                            float minimum = 0.0f, float maximum = 0.0f,
                     std::string_view format = "%.3f") override;
            bool InputInt(std::string_view label, int* value, int step = 1,
                          int step_fast = 100) override;
            bool SliderInt(std::string_view label, int* value, int minimum,
                           int maximum) override;
            bool SliderFloat(std::string_view label, float* value, float minimum,
                             float maximum, std::string_view format = "%.3f") override;
    bool SliderAngle(std::string_view label, float* radians,
                     float minimum_degrees = -360.0f,
                     float maximum_degrees = 360.0f) override;
    bool ColorEdit3(std::string_view label, Vec3* color) override;
    bool ColorEdit4(std::string_view label, Vec4* color) override;
    bool Combo(std::string_view label, int* selected_index,
               std::span<const std::string_view> items) override;
    bool Button(std::string_view label) override;
    bool Selectable(std::string_view label, bool selected = false) override;
    bool CollapsingHeader(std::string_view label,
                          bool default_open = false) override;
    bool TreeNode(std::string_view label, bool default_open = false) override;
    void TreePop() override;
    bool BeginChild(std::string_view child_id, float width, float height,
                    bool border = true) override;
    void EndChild() override;
    bool BeginTable(std::string_view table_id, int column_count) override;
    void TableSetupColumn(std::string_view label) override;
    void TableHeadersRow() override;
    void TableNextRow() override;
    bool TableNextColumn() override;
    void EndTable() override;
    bool Image(TextureHandle texture, float width, float height,
               std::string_view item_id = {}) override;
            bool Canvas(std::string_view item_id, float width, float height) override;
            void DrawLine(const Vec2& from, const Vec2& to, const Vec4& color,
                  float thickness = 1.0f) override;
    void DrawCircleFilled(const Vec2& center, float radius,
                          const Vec4& color) override;
    bool IsItemHovered() const override;
    bool IsItemActive() const override;
    bool IsItemClicked(MouseButton button = MouseButton::Left) const override;
    Vec2 GetItemRectMin() const override;
    Vec2 GetItemRectMax() const override;
    Vec2 GetMousePosition() const override;
    bool BeginDragDropSource(std::string_view payload_type,
                             std::string_view payload) override;
    void EndDragDropSource() override;
    bool BeginDragDropTarget() override;
    bool BeginWindowDragDropTarget() override;
    bool AcceptDragDropPayload(std::string_view payload_type,
                               std::string* payload) override;
    void EndDragDropTarget() override;

    bool WantsKeyboardCapture() const override;
    bool WantsMouseCapture() const override;

private:
    void RecordFrameTextureRead(TextureHandle texture);

    bool initialized_ = false;
    IRHISwapchain* swapchain_ = nullptr;
    PerformanceStats* performance_stats_ = nullptr;
    IRenderer* renderer_ = nullptr;
    std::vector<TextureHandle> frame_texture_reads_;
};

}  // namespace

bool MetalImGuiLayer::Initialize(IWindow* window, IRHIDevice* device,
                                 IRHISwapchain* swapchain,
                                 const std::vector<std::string>& font_paths) {
        if (!window || !device || !swapchain)
            return false;
    auto* metal_device = AsMetal<MetalRHIDevice>(device);
    if (!metal_device || !metal_device->NativeDevice()) {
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
    if (!ImGui_ImplGlfw_InitForOther(glfw_window, true)) {
        ImGui::DestroyContext();
        return false;
    }
    if (!ImGui_ImplMetal_Init(metal_device->NativeDevice())) {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    swapchain_ = swapchain;
    initialized_ = true;
    return true;
}

void MetalImGuiLayer::Shutdown() {
        if (!initialized_)
            return;
    frame_texture_reads_.clear();
    ImGui_ImplMetal_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    swapchain_ = nullptr;
    initialized_ = false;
}

void MetalImGuiLayer::BeginFrame() {
        if (!initialized_ || !swapchain_)
            return;
    frame_texture_reads_.clear();

        auto* metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain_);
        if (!metal_swapchain || !metal_swapchain->IsValid()) {
            return;
        }
    auto* color_texture =
            static_cast<MTL::Texture*>(metal_swapchain->NativeImageView(0));
    if (!color_texture) {
        return;
    }

    MTL::RenderPassDescriptor* pass_desc =
        MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color_attachment = pass_desc->colorAttachments()->object(0);
    color_attachment->setTexture(color_texture);
    color_attachment->setLoadAction(MTL::LoadActionLoad);
    color_attachment->setStoreAction(MTL::StoreActionStore);
        if (auto* depth_texture = static_cast<MTL::Texture*>(
                metal_swapchain->NativeDepthImageView())) {
        auto* depth_attachment = pass_desc->depthAttachment();
        depth_attachment->setTexture(depth_texture);
        depth_attachment->setLoadAction(MTL::LoadActionLoad);
        depth_attachment->setStoreAction(MTL::StoreActionStore);
    }

    ImGui_ImplMetal_NewFrame(pass_desc);
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void MetalImGuiLayer::EndFrame() {
        if (initialized_)
            ImGui::Render();
}

void MetalImGuiLayer::Render(IRHICommandBuffer* command_buffer) {
        if (!initialized_ || !command_buffer)
            return;
    auto* metal_command_buffer =
        AsMetal<MetalRHICommandBuffer>(command_buffer);
    if (!metal_command_buffer || !metal_command_buffer->NativeCommandBuffer() ||
        !metal_command_buffer->NativeRenderEncoder()) {
        return;
    }
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (performance_stats_) {
        uint64_t draw_calls = 0;
        uint64_t triangles = 0;
        CountImGuiDraws(draw_data, &draw_calls, &triangles);
            performance_stats_->RecordDrawCalls(draw_calls, triangles,
                                                PerformanceDrawCategory::UI);
    }
        ImGui_ImplMetal_RenderDrawData(draw_data,
                                       metal_command_buffer->NativeCommandBuffer(),
        metal_command_buffer->NativeRenderEncoder());
}

void MetalImGuiLayer::SetNextWindowSize(float width, float height,
                                        ToolUICondition condition) {
        const ImGuiCond imgui_condition = condition == ToolUICondition::Always
                                              ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowSize(ImVec2(width, height), imgui_condition);
}

    void MetalImGuiLayer::SetNextWindowPosition(float x, float y,
                                                ToolUICondition condition) {
        const ImGuiCond imgui_condition = condition == ToolUICondition::Always
                                              ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(x, y), imgui_condition);
}

float MetalImGuiLayer::GetDisplayWidth() const {
    return ImGui::GetIO().DisplaySize.x;
}

float MetalImGuiLayer::GetDisplayHeight() const {
    return ImGui::GetIO().DisplaySize.y;
}

float MetalImGuiLayer::GetContentRegionAvailableWidth() const {
    return ImGui::GetContentRegionAvail().x;
}

float MetalImGuiLayer::GetContentRegionAvailableHeight() const {
    return ImGui::GetContentRegionAvail().y;
}

bool MetalImGuiLayer::BeginWindow(std::string_view title) {
    const std::string title_string(title);
    return ImGui::Begin(title_string.c_str());
}

void MetalImGuiLayer::EndWindow() {
    ImGui::End();
}

bool MetalImGuiLayer::IsWindowFocused() const {
    return initialized_ && ImGui::IsWindowFocused();
}

bool MetalImGuiLayer::BeginMainMenuBar() {
    return ImGui::BeginMainMenuBar();
}

void MetalImGuiLayer::EndMainMenuBar() {
    ImGui::EndMainMenuBar();
}

bool MetalImGuiLayer::BeginMenu(std::string_view label, bool enabled) {
    const std::string label_string(label);
    return ImGui::BeginMenu(label_string.c_str(), enabled);
}

void MetalImGuiLayer::EndMenu() {
    ImGui::EndMenu();
}

bool MetalImGuiLayer::MenuItem(std::string_view label,
                               std::string_view shortcut, bool selected,
                               bool enabled) {
    const std::string label_string(label);
    const std::string shortcut_string(shortcut);
    return ImGui::MenuItem(label_string.c_str(), shortcut_string.c_str(),
                           selected, enabled);
}

bool MetalImGuiLayer::BeginPopupContextItem(std::string_view popup_id) {
    const std::string id_string(popup_id);
    return initialized_ && ImGui::BeginPopupContextItem(
        popup_id.empty() ? nullptr : id_string.c_str());
}

bool MetalImGuiLayer::BeginPopupContextWindow(std::string_view popup_id) {
    const std::string id_string(popup_id);
    return initialized_ && ImGui::BeginPopupContextWindow(
        popup_id.empty() ? nullptr : id_string.c_str());
}

void MetalImGuiLayer::OpenPopup(std::string_view popup_id) {
    if (!initialized_ || popup_id.empty()) {
        return;
    }

    const std::string id_string(popup_id);
    ImGui::OpenPopup(id_string.c_str());
}

bool MetalImGuiLayer::BeginPopupModal(std::string_view popup_id) {
    if (!initialized_ || popup_id.empty()) {
        return false;
    }

    const std::string id_string(popup_id);
        return ImGui::BeginPopupModal(id_string.c_str(), nullptr,
                                      ImGuiWindowFlags_AlwaysAutoResize);
}

void MetalImGuiLayer::CloseCurrentPopup() {
    if (!initialized_) {
        return;
    }

    ImGui::CloseCurrentPopup();
}

void MetalImGuiLayer::EndPopup() {
    ImGui::EndPopup();
}

void MetalImGuiLayer::Text(std::string_view text) {
    if (text.empty()) {
        ImGui::TextUnformatted("");
        return;
    }
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
}

void MetalImGuiLayer::TextFormat(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    ImGui::TextV(format, arguments);
    va_end(arguments);
}

void MetalImGuiLayer::Separator() {
    ImGui::Separator();
}

void MetalImGuiLayer::SameLine() {
    ImGui::SameLine();
}

void MetalImGuiLayer::BeginDisabled(bool disabled) {
    ImGui::BeginDisabled(disabled);
}

void MetalImGuiLayer::EndDisabled() {
    ImGui::EndDisabled();
}

void MetalImGuiLayer::SetItemTooltip(std::string_view text) {
    const std::string text_string(text);
    ImGui::SetItemTooltip("%s", text_string.c_str());
}

bool MetalImGuiLayer::Checkbox(std::string_view label, bool* value) {
    const std::string label_string(label);
    return ImGui::Checkbox(label_string.c_str(), value);
}

bool MetalImGuiLayer::InputText(std::string_view label, std::string* value) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::InputText(label_string.c_str(), value);
}

bool MetalImGuiLayer::InputFloat(std::string_view label, float* value,
                                 float step, float step_fast,
                                 std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::InputFloat(label_string.c_str(), value, step, step_fast,
                             format_string.c_str());
}

bool MetalImGuiLayer::InputFloat3(std::string_view label, Vec3* value,
                                  std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::InputFloat3(label_string.c_str(), &value->x,
                              format_string.c_str());
}

bool MetalImGuiLayer::DragFloat(std::string_view label, float* value,
                                float speed, float minimum, float maximum,
                                std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::DragFloat(label_string.c_str(), value, speed, minimum,
                            maximum, format_string.c_str());
}

bool MetalImGuiLayer::DragFloat3(std::string_view label, Vec3* value,
                                 float speed, float minimum, float maximum,
                                 std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::DragFloat3(label_string.c_str(), &value->x, speed, minimum,
                             maximum, format_string.c_str());
}

    bool MetalImGuiLayer::InputInt(std::string_view label, int* value, int step,
                                   int step_fast) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::InputInt(label_string.c_str(), value, step, step_fast);
}

    bool MetalImGuiLayer::SliderInt(std::string_view label, int* value, int minimum,
                                    int maximum) {
    const std::string label_string(label);
    return ImGui::SliderInt(label_string.c_str(), value, minimum, maximum);
}

bool MetalImGuiLayer::SliderFloat(std::string_view label, float* value,
                                  float minimum, float maximum,
                                  std::string_view format) {
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::SliderFloat(label_string.c_str(), value, minimum, maximum,
                              format_string.c_str());
}

bool MetalImGuiLayer::SliderAngle(std::string_view label, float* radians,
                                  float minimum_degrees,
                                  float maximum_degrees) {
    const std::string label_string(label);
    return ImGui::SliderAngle(label_string.c_str(), radians, minimum_degrees,
                              maximum_degrees);
}

bool MetalImGuiLayer::ColorEdit3(std::string_view label, Vec3* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit3(label_string.c_str(), &color->x);
}

bool MetalImGuiLayer::ColorEdit4(std::string_view label, Vec4* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit4(label_string.c_str(), &color->x);
}

bool MetalImGuiLayer::Combo(std::string_view label, int* selected_index,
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

bool MetalImGuiLayer::Button(std::string_view label) {
    const std::string label_string(label);
    return ImGui::Button(label_string.c_str());
}

bool MetalImGuiLayer::Selectable(std::string_view label, bool selected) {
    const std::string label_string(label);
    return ImGui::Selectable(label_string.c_str(), selected);
}

    bool MetalImGuiLayer::CollapsingHeader(std::string_view label,
                                           bool default_open) {
    const std::string label_string(label);
    const ImGuiTreeNodeFlags flags =
        default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    return ImGui::CollapsingHeader(label_string.c_str(), flags);
}

bool MetalImGuiLayer::TreeNode(std::string_view label, bool default_open) {
    const std::string label_string(label);
    const ImGuiTreeNodeFlags flags =
        default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    return ImGui::TreeNodeEx(label_string.c_str(), flags);
}

void MetalImGuiLayer::TreePop() {
    ImGui::TreePop();
}

    bool MetalImGuiLayer::BeginChild(std::string_view child_id, float width,
                                     float height, bool border) {
    if (!initialized_) {
        return false;
    }

    const std::string id_string(child_id);
        return ImGui::BeginChild(id_string.c_str(), ImVec2(width, height),
                                 border ? ImGuiChildFlags_Borders
                                        : ImGuiChildFlags_None);
}

void MetalImGuiLayer::EndChild() {
    ImGui::EndChild();
}

    bool MetalImGuiLayer::BeginTable(std::string_view table_id, int column_count) {
    if (!initialized_ || column_count <= 0) {
        return false;
    }

    const std::string id_string(table_id);
        return ImGui::BeginTable(id_string.c_str(), column_count,
                                 ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_Resizable);
}

void MetalImGuiLayer::TableSetupColumn(std::string_view label) {
    const std::string label_string(label);
    ImGui::TableSetupColumn(label_string.c_str());
}

void MetalImGuiLayer::TableHeadersRow() {
    ImGui::TableHeadersRow();
}

void MetalImGuiLayer::TableNextRow() {
    ImGui::TableNextRow();
}

bool MetalImGuiLayer::TableNextColumn() {
    return ImGui::TableNextColumn();
}

void MetalImGuiLayer::EndTable() {
    ImGui::EndTable();
}

bool MetalImGuiLayer::Image(TextureHandle texture, float width, float height,
                            std::string_view item_id) {
        if (!renderer_ || texture == INVALID_TEXTURE || width <= 0.0f ||
            height <= 0.0f) {
        return false;
    }

    TextureBindingInfo binding;
        if (!renderer_->GetTextureBinding(texture, &binding) || !binding.texture ||
            binding.depth) {
        return false;
    }

        auto* metal_texture = AsMetal<MetalRHITexture>(binding.texture);
        MTL::Texture* native_texture = metal_texture && metal_texture->IsValid()
                                           ? metal_texture->NativeTexture()
                                           : nullptr;
    if (!native_texture) {
        return false;
    }

    RecordFrameTextureRead(texture);
    ImTextureID texture_id =
            static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(native_texture));
    const ImTextureRef texture_ref(texture_id);
    const TextureSamplingRegion& region = binding.sampling_region;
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

    bool MetalImGuiLayer::Canvas(std::string_view item_id, float width,
                                 float height) {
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

void MetalImGuiLayer::DrawLine(const Vec2& from, const Vec2& to,
                               const Vec4& color, float thickness) {
    if (!initialized_) {
        return;
    }
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(from.x, from.y), ImVec2(to.x, to.y),
        ImGui::ColorConvertFloat4ToU32(
            ImVec4(color.x, color.y, color.z, color.w)),
        std::max(1.0f, thickness));
}

void MetalImGuiLayer::DrawCircleFilled(const Vec2& center, float radius,
                                       const Vec4& color) {
    if (!initialized_ || radius <= 0.0f) {
        return;
    }
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(center.x, center.y), radius,
        ImGui::ColorConvertFloat4ToU32(
            ImVec4(color.x, color.y, color.z, color.w)));
}

bool MetalImGuiLayer::IsItemHovered() const {
    return initialized_ && ImGui::IsItemHovered();
}

bool MetalImGuiLayer::IsItemActive() const {
    return initialized_ && ImGui::IsItemActive();
}

bool MetalImGuiLayer::IsItemClicked(MouseButton button) const {
    return initialized_ && ImGui::IsItemClicked(ToImGuiMouseButton(button));
}

Vec2 MetalImGuiLayer::GetItemRectMin() const {
    const ImVec2 min = ImGui::GetItemRectMin();
    return Vec2(min.x, min.y);
}

Vec2 MetalImGuiLayer::GetItemRectMax() const {
    const ImVec2 max = ImGui::GetItemRectMax();
    return Vec2(max.x, max.y);
}

Vec2 MetalImGuiLayer::GetMousePosition() const {
    const ImVec2 position = ImGui::GetMousePos();
    return Vec2(position.x, position.y);
}

bool MetalImGuiLayer::BeginDragDropSource(std::string_view payload_type,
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

void MetalImGuiLayer::EndDragDropSource() {
    ImGui::EndDragDropSource();
}

bool MetalImGuiLayer::BeginDragDropTarget() {
    return initialized_ && ImGui::BeginDragDropTarget();
}

bool MetalImGuiLayer::BeginWindowDragDropTarget() {
    if (!initialized_) {
        return false;
    }

    ImGuiWindow* window = ImGui::GetCurrentWindowRead();
    if (!window || window->SkipItems) {
        return false;
    }
    return ImGui::BeginDragDropTargetCustom(window->InnerRect, window->ID);
}

bool MetalImGuiLayer::AcceptDragDropPayload(std::string_view payload_type,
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

void MetalImGuiLayer::EndDragDropTarget() {
    ImGui::EndDragDropTarget();
}

void MetalImGuiLayer::RecordFrameTextureRead(TextureHandle texture) {
    if (std::find(frame_texture_reads_.begin(), frame_texture_reads_.end(),
                  texture) == frame_texture_reads_.end()) {
        frame_texture_reads_.push_back(texture);
    }
}

bool MetalImGuiLayer::WantsKeyboardCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureKeyboard;
}

bool MetalImGuiLayer::WantsMouseCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureMouse;
}

std::unique_ptr<ToolUIBackend> CreateMetalToolUIBackend() {
    return std::make_unique<MetalImGuiLayer>();
}

}  // namespace leisure
