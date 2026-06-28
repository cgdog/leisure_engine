#pragma once

#include "ui/tool_ui_backend.h"

namespace leisure {

class ImGuiLayer final : public ToolUIBackend {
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
    void OnSwapchainRecreated(IRHISwapchain* swapchain) override;

    void SetNextWindowSize(
        float width, float height,
        ToolUICondition condition = ToolUICondition::FirstUse) override;
    void SetNextWindowPosition(
        float x, float y,
        ToolUICondition condition = ToolUICondition::FirstUse) override;
    float GetDisplayWidth() const override;
    float GetDisplayHeight() const override;
    bool BeginWindow(std::string_view title) override;
    void EndWindow() override;
    void Text(std::string_view text) override;
    void TextFormat(const char* format, ...) override;
    void Separator() override;
    bool Checkbox(std::string_view label, bool* value) override;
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

    bool WantsKeyboardCapture() const override;
    bool WantsMouseCapture() const override;

private:
    bool initialized_ = false;
    PerformanceStats* performance_stats_ = nullptr;
};

}  // namespace leisure
