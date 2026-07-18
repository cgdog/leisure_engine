#include "ui/tool_ui_backend.h"

#include "leisure/rhi/rhi_factory.h"

#include <leisure/core/logger.h>

#include <cstdarg>
#include <memory>

namespace leisure {
namespace {

class NullToolUIBackend final : public ToolUIBackend {
public:
    bool Initialize(IWindow*, IRHIDevice*, IRHISwapchain*,
                    const std::vector<std::string>&) override {
        LOG_WARN(
            "ToolUI backend is not implemented for the selected RHI backend; "
            "development controls will be hidden");
        initialized_ = true;
        return true;
    }

    void Shutdown() override { initialized_ = false; }
    void BeginFrame() override {}
    void EndFrame() override {}
    void Render(IRHICommandBuffer*) override {}
    void SetPerformanceStats(PerformanceStats*) override {}
    void SetRenderer(IRenderer*) override {}
    std::span<const TextureHandle> GetFrameTextureReads() const override {
        return {};
    }
    void OnSwapchainRecreated(IRHISwapchain*) override {}
    void SetNextWindowSize(float, float, ToolUICondition) override {}
    void SetNextWindowPosition(float, float, ToolUICondition) override {}
    float GetDisplayWidth() const override { return 0.0f; }
    float GetDisplayHeight() const override { return 0.0f; }
    float GetContentRegionAvailableWidth() const override { return 0.0f; }
    float GetContentRegionAvailableHeight() const override { return 0.0f; }
    bool BeginWindow(std::string_view) override { return false; }
    void EndWindow() override {}
    bool IsWindowFocused() const override { return false; }
    bool BeginMainMenuBar() override { return false; }
    void EndMainMenuBar() override {}
    bool BeginMenu(std::string_view, bool) override { return false; }
    void EndMenu() override {}
    bool MenuItem(std::string_view, std::string_view, bool, bool) override {
        return false;
    }
    bool BeginPopupContextItem(std::string_view) override { return false; }
    bool BeginPopupContextWindow(std::string_view) override { return false; }
    void OpenPopup(std::string_view) override {}
    bool BeginPopupModal(std::string_view) override { return false; }
    void CloseCurrentPopup() override {}
    void EndPopup() override {}
    void Text(std::string_view) override {}
    void TextFormat(const char*, ...) override {}
    void Separator() override {}
    void SameLine() override {}
    void BeginDisabled(bool = true) override {}
    void EndDisabled() override {}
    void SetItemTooltip(std::string_view) override {}
    bool Checkbox(std::string_view, bool*) override { return false; }
    bool InputText(std::string_view, std::string*) override { return false; }
    bool InputFloat(std::string_view, float*, float, float,
                    std::string_view) override {
        return false;
    }
    bool InputFloat3(std::string_view, Vec3*, std::string_view) override {
        return false;
    }
    bool DragFloat(std::string_view, float*, float, float, float,
                   std::string_view) override {
        return false;
    }
    bool DragFloat3(std::string_view, Vec3*, float, float, float,
                    std::string_view) override {
        return false;
    }
    bool InputInt(std::string_view, int*, int, int) override {
        return false;
    }
    bool SliderInt(std::string_view, int*, int, int) override { return false; }
    bool SliderFloat(std::string_view, float*, float, float,
                     std::string_view) override {
        return false;
    }
    bool SliderAngle(std::string_view, float*, float, float) override {
        return false;
    }
    bool ColorEdit3(std::string_view, Vec3*) override { return false; }
    bool ColorEdit4(std::string_view, Vec4*) override { return false; }
    bool Combo(std::string_view, int*,
               std::span<const std::string_view>) override {
        return false;
    }
    bool Button(std::string_view) override { return false; }
    bool Selectable(std::string_view, bool) override { return false; }
    bool CollapsingHeader(std::string_view, bool) override { return false; }
    bool TreeNode(std::string_view, bool) override { return false; }
    void TreePop() override {}
    bool BeginChild(std::string_view, float, float, bool) override {
        return false;
    }
    void EndChild() override {}
    bool BeginTable(std::string_view, int) override { return false; }
    void TableSetupColumn(std::string_view) override {}
    void TableHeadersRow() override {}
    void TableNextRow() override {}
    bool TableNextColumn() override { return false; }
    void EndTable() override {}
    bool Image(TextureHandle, float, float, std::string_view) override {
        return false;
    }
    bool Canvas(std::string_view, float, float) override { return false; }
    void DrawLine(const Vec2&, const Vec2&, const Vec4&, float) override {}
    void DrawCircleFilled(const Vec2&, float, const Vec4&) override {}
    bool IsItemHovered() const override { return false; }
    bool IsItemActive() const override { return false; }
    bool IsItemClicked(MouseButton) const override { return false; }
    Vec2 GetItemRectMin() const override { return Vec2(0.0f); }
    Vec2 GetItemRectMax() const override { return Vec2(0.0f); }
    Vec2 GetMousePosition() const override { return Vec2(0.0f); }
    bool BeginDragDropSource(std::string_view,
                             std::string_view) override {
        return false;
    }
    void EndDragDropSource() override {}
    bool BeginDragDropTarget() override { return false; }
    bool BeginWindowDragDropTarget() override { return false; }
    bool AcceptDragDropPayload(std::string_view,
                               std::string*) override {
        return false;
    }
    void EndDragDropTarget() override {}
    bool WantsKeyboardCapture() const override { return false; }
    bool WantsMouseCapture() const override { return false; }

private:
    bool initialized_ = false;
};

}  // namespace

std::unique_ptr<ToolUIBackend> CreateNullToolUIBackend() {
    return std::make_unique<NullToolUIBackend>();
}

std::unique_ptr<ToolUIBackend> CreateToolUIBackend(RHIBackend backend) {
    switch (backend) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return CreateVulkanToolUIBackend();
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return CreateMetalToolUIBackend();
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12ToolUIBackend();
#else
            break;
#endif
    }

    LOG_WARN("Using null ToolUI backend for {}", GetRHIBackendName(backend));
    return CreateNullToolUIBackend();
}

std::unique_ptr<ToolUIBackend> CreateToolUIBackend() {
#if defined(LEISURE_DEFAULT_RHI_BACKEND_METAL)
    return CreateToolUIBackend(RHIBackend::Metal);
#elif defined(LEISURE_DEFAULT_RHI_BACKEND_D3D12)
    return CreateToolUIBackend(RHIBackend::D3D12);
#else
    return CreateToolUIBackend(RHIBackend::Vulkan);
#endif
}

}  // namespace leisure
