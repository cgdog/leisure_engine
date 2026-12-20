#include "ui/imgui_layer.h"

#include "core/platform/web/web_window.h"
#include "leisure/render/render_texture.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/webgpu/webgpu_interop.h"

#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_wgpu.h>
#include <emscripten/html5.h>

namespace leisure {
namespace {

WGPUTextureFormat ColorFormat(RHIFormat format) {
    switch (format) {
        case RHIFormat::B8G8R8A8_SRGB:
            return WGPUTextureFormat_BGRA8UnormSrgb;
        case RHIFormat::R8G8B8A8_SRGB:
            return WGPUTextureFormat_RGBA8UnormSrgb;
        case RHIFormat::B8G8R8A8_UNORM:
            return WGPUTextureFormat_BGRA8Unorm;
        case RHIFormat::R8G8B8A8_UNORM:
            return WGPUTextureFormat_RGBA8Unorm;
        default:
            return WGPUTextureFormat_Undefined;
    }
}

// Embedded GLFW's ImGui backend ignores quantized GLFW scroll events.
// Handle the DOM wheel directly without installing ImGui's resize callback:
// WebWindow owns canvas/DPR changes at the boundary between frames.
bool OnWheel(int, const EmscriptenWheelEvent* event, void*) {
    const float scale = event->deltaMode == DOM_DELTA_PIXEL  ? 0.01f
                        : event->deltaMode == DOM_DELTA_LINE ? 1.0f / 3.0f
                                                             : 80.0f;
    ImGui::GetIO().AddMouseWheelEvent(-static_cast<float>(event->deltaX) * scale,
                                      -static_cast<float>(event->deltaY) * scale);
    return true;
}

class WebGPUImGuiLayer final : public ImGuiLayer {
public:
    bool Initialize(IWindow* window, IRHIDevice* device, IRHISwapchain* swapchain,
                    const std::vector<std::string>& font_paths) override {
        if (!window || !device || !swapchain) {
            return false;
        }
        auto* glfw_window = GetWebGlfwWindow(window);
        ImGui_ImplWGPU_InitInfo info;
        info.Device = GetWebGPUDevice(device);
        info.NumFramesInFlight = static_cast<int>(swapchain->GetImageCount());
        info.RenderTargetFormat = ColorFormat(swapchain->GetColorFormat());
        if (!glfw_window || !info.Device || info.NumFramesInFlight < 1 ||
            info.RenderTargetFormat == WGPUTextureFormat_Undefined) {
            return false;
        }

        CreateContext(font_paths);
        if (!ImGui_ImplGlfw_InitForOther(glfw_window, true)) {
            ImGui::DestroyContext();
            return false;
        }
        if (!ImGui_ImplWGPU_Init(&info)) {
            ImGui_ImplGlfw_Shutdown();
            ImGui::DestroyContext();
            return false;
        }
        canvas_ = static_cast<const char*>(window->GetNativeHandle().handle);
        emscripten_set_wheel_callback(canvas_, nullptr, false, OnWheel);
        initialized_ = true;
        return true;
    }

    void Shutdown() override {
        if (!initialized_) {
            return;
        }
        emscripten_set_wheel_callback(canvas_, nullptr, false, nullptr);
        frame_texture_reads_.clear();
        ImGui_ImplWGPU_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        initialized_ = false;
    }

    void BeginFrame() override {
        if (!initialized_) {
            return;
        }
        frame_texture_reads_.clear();
        ImGui_ImplWGPU_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
    }

    void Render(IRHICommandBuffer* command_buffer) override {
        if (initialized_ && command_buffer) {
            if (auto pass = GetWebGPURenderPass(command_buffer)) {
                ImGui_ImplWGPU_RenderDrawData(GetDrawData(), pass);
            }
        }
    }

    // Browser resizes preserve the device, color format and frame slot count.
    void OnSwapchainRecreated(IRHISwapchain*) override {}

private:
    ImTextureID ResolveImageTexture(TextureHandle,
                                    const TextureBindingInfo& binding) override {
        const auto view = GetWebGPUTextureView(binding.texture);
        return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(view));
    }

    const char* canvas_ = nullptr;
};

}  // namespace

std::unique_ptr<ToolUIBackend> CreateWebGPUToolUIBackend() {
    return std::make_unique<WebGPUImGuiLayer>();
}

}  // namespace leisure
