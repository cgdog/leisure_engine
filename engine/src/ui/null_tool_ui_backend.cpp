#include "ui/tool_ui_backend.h"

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
    void OnSwapchainRecreated(IRHISwapchain*) override {}
    void SetNextWindowSize(float, float, ToolUICondition) override {}
    void SetNextWindowPosition(float, float, ToolUICondition) override {}
    float GetDisplayWidth() const override { return 0.0f; }
    float GetDisplayHeight() const override { return 0.0f; }
    bool BeginWindow(std::string_view) override { return false; }
    void EndWindow() override {}
    void Text(std::string_view) override {}
    void TextFormat(const char*, ...) override {}
    void Separator() override {}
    bool Checkbox(std::string_view, bool*) override { return false; }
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
    bool WantsKeyboardCapture() const override { return false; }
    bool WantsMouseCapture() const override { return false; }

private:
    bool initialized_ = false;
};

}  // namespace

std::unique_ptr<ToolUIBackend> CreateToolUIBackend() {
    return std::make_unique<NullToolUIBackend>();
}

}  // namespace leisure
