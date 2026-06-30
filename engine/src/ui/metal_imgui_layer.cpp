#include "ui/tool_ui_backend.h"

#include "leisure/core/performance_stats.h"
#include "leisure/core/window.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/metal/metal_rhi_backend.h"

#include <leisure/core/logger.h>

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_metal.h>
#include <imgui.h>

#include <algorithm>
#include <cstdarg>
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

std::filesystem::path ResolveUIFontPath(
    const std::vector<std::string>& configured_paths) {
    std::vector<std::filesystem::path> candidates;
    for (const std::string& path : configured_paths) {
        if (!path.empty()) {
            candidates.emplace_back(path);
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
        LOG_WARN(
            "ToolUI did not find a CJK-capable UI font; "
            "falling back to Dear ImGui default font");
        return;
    }

    ImFont* font = io.Fonts->AddFontFromFileTTF(
        font_path.string().c_str(), 16.0f);
    if (!font) {
        io.Fonts->AddFontDefault();
        LOG_WARN(
            "Failed to load ToolUI font '{}'; "
            "falling back to Dear ImGui default font",
            font_path.string());
        return;
    }
    LOG_INFO("ToolUI font loaded: {}", font_path.string());
}

void CountImGuiDraws(
    const ImDrawData* draw_data, uint64_t* draw_calls,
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
    IRHISwapchain* swapchain_ = nullptr;
    PerformanceStats* performance_stats_ = nullptr;
};

}  // namespace

bool MetalImGuiLayer::Initialize(IWindow* window, IRHIDevice* device,
                                 IRHISwapchain* swapchain,
                                 const std::vector<std::string>& font_paths) {
    if (!window || !device || !swapchain) return false;
    auto* metal_device = dynamic_cast<MetalRHIDevice*>(device);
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

    auto* glfw_window = static_cast<GLFWwindow*>(window->GetNativeWindow());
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
    if (!initialized_) return;
    ImGui_ImplMetal_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    swapchain_ = nullptr;
    initialized_ = false;
}

void MetalImGuiLayer::BeginFrame() {
    if (!initialized_ || !swapchain_) return;

    auto* color_texture =
        static_cast<MTL::Texture*>(swapchain_->GetNativeImageView(0));
    if (!color_texture) {
        return;
    }

    MTL::RenderPassDescriptor* pass_desc =
        MTL::RenderPassDescriptor::renderPassDescriptor();
    auto* color_attachment = pass_desc->colorAttachments()->object(0);
    color_attachment->setTexture(color_texture);
    color_attachment->setLoadAction(MTL::LoadActionLoad);
    color_attachment->setStoreAction(MTL::StoreActionStore);
    if (auto* depth_texture =
            static_cast<MTL::Texture*>(swapchain_->GetDepthImageView())) {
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
    if (initialized_) ImGui::Render();
}

void MetalImGuiLayer::Render(IRHICommandBuffer* command_buffer) {
    if (!initialized_ || !command_buffer) return;
    auto* metal_command_buffer =
        dynamic_cast<MetalRHICommandBuffer*>(command_buffer);
    if (!metal_command_buffer || !metal_command_buffer->NativeCommandBuffer() ||
        !metal_command_buffer->NativeRenderEncoder()) {
        return;
    }
    ImDrawData* draw_data = ImGui::GetDrawData();
    if (performance_stats_) {
        uint64_t draw_calls = 0;
        uint64_t triangles = 0;
        CountImGuiDraws(draw_data, &draw_calls, &triangles);
        performance_stats_->RecordDrawCalls(
            draw_calls, triangles, PerformanceDrawCategory::UI);
    }
    ImGui_ImplMetal_RenderDrawData(
        draw_data, metal_command_buffer->NativeCommandBuffer(),
        metal_command_buffer->NativeRenderEncoder());
}

void MetalImGuiLayer::SetNextWindowSize(float width, float height,
                                        ToolUICondition condition) {
    const ImGuiCond imgui_condition =
        condition == ToolUICondition::Always ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowSize(ImVec2(width, height), imgui_condition);
}

void MetalImGuiLayer::SetNextWindowPosition(
    float x, float y, ToolUICondition condition) {
    const ImGuiCond imgui_condition =
        condition == ToolUICondition::Always ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(x, y), imgui_condition);
}

float MetalImGuiLayer::GetDisplayWidth() const {
    return ImGui::GetIO().DisplaySize.x;
}

float MetalImGuiLayer::GetDisplayHeight() const {
    return ImGui::GetIO().DisplaySize.y;
}

bool MetalImGuiLayer::BeginWindow(std::string_view title) {
    const std::string title_string(title);
    return ImGui::Begin(title_string.c_str());
}

void MetalImGuiLayer::EndWindow() {
    ImGui::End();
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

bool MetalImGuiLayer::Checkbox(std::string_view label, bool* value) {
    const std::string label_string(label);
    return ImGui::Checkbox(label_string.c_str(), value);
}

bool MetalImGuiLayer::SliderInt(std::string_view label, int* value,
                                int minimum, int maximum) {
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
