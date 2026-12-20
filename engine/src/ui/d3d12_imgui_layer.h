#pragma once

#include "ui/tool_ui_backend.h"

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include <imgui.h>

namespace leisure {

class D3D12ImGuiLayer final : public ToolUIBackend {
public:
    ~D3D12ImGuiLayer() override;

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
    void OnSwapchainRecreated(IRHISwapchain* swapchain) override;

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
    bool InputFloat(std::string_view label, float* value,
                    float step = 0.0f, float step_fast = 0.0f,
                    std::string_view format = "%.3f") override;
    bool InputFloat3(std::string_view label, Vec3* value,
                     std::string_view format = "%.3f") override;
    bool DragFloat(std::string_view label, float* value,
                   float speed = 1.0f,
                   float minimum = 0.0f,
                   float maximum = 0.0f,
                   std::string_view format = "%.3f") override;
    bool DragFloat3(std::string_view label, Vec3* value,
                    float speed = 1.0f,
                    float minimum = 0.0f,
                    float maximum = 0.0f,
                    std::string_view format = "%.3f") override;
    bool InputInt(std::string_view label, int* value,
                  int step = 1, int step_fast = 100) override;
    bool SliderInt(std::string_view label, int* value,
                   int minimum, int maximum) override;
    bool SliderFloat(std::string_view label, float* value,
                     float minimum, float maximum,
                     std::string_view format = "%.3f") override;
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
    bool Canvas(std::string_view item_id,
                float width, float height) override;
    void DrawLine(const Vec2& from, const Vec2& to,
                  const Vec4& color,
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
    struct DescriptorHeapState;

    struct TextureBinding {
        ImTextureID texture_id = ImTextureID_Invalid;
        void* texture_key = nullptr;
        uint32_t descriptor_index = UINT32_MAX;
    };

    ImTextureID ResolveImageTexture(TextureHandle texture);
    void RecordFrameTextureRead(TextureHandle texture);

    bool initialized_ = false;
    IRHIDevice* device_ = nullptr;
    PerformanceStats* performance_stats_ = nullptr;
    IRenderer* renderer_ = nullptr;
    std::unique_ptr<DescriptorHeapState> descriptor_heap_state_;
    std::unordered_map<TextureHandle, TextureBinding> image_textures_;
    std::vector<TextureHandle> frame_texture_reads_;
};

}  // namespace leisure
