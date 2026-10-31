#include "ui/d3d12_imgui_layer.h"

#include "leisure/core/performance_stats.h"
#include "leisure/core/window.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "rhi/backend/d3d12/d3d12_rhi_backend.h"

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_dx12.h>
#include <d3d12.h>
#include <dxgiformat.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <leisure/core/logger.h>
#include <misc/cpp/imgui_stdlib.h>
#include <wrl/client.h>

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

DXGI_FORMAT ToD3D12ImGuiFormat(RHIFormat format) {
    switch (format) {
        case RHIFormat::R8G8B8A8_UNORM:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        case RHIFormat::R8G8B8A8_SRGB:
            return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        case RHIFormat::B8G8R8A8_UNORM:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case RHIFormat::B8G8R8A8_SRGB:
            return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        default:
            return DXGI_FORMAT_UNKNOWN;
    }
}

}  // namespace

struct D3D12ImGuiLayer::DescriptorHeapState {
    bool Initialize(ID3D12Device* device, uint32_t descriptor_capacity) {
        if (!device || descriptor_capacity == 0) {
            return false;
        }
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = descriptor_capacity;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(device->CreateDescriptorHeap(
                &desc, IID_PPV_ARGS(heap.ReleaseAndGetAddressOf())))) {
            return false;
        }
        increment = device->GetDescriptorHandleIncrementSize(desc.Type);
        capacity = descriptor_capacity;
        in_use.assign(capacity, false);
        return increment != 0;
    }

    bool Allocate(D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
                  D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu,
                  uint32_t* out_index = nullptr) {
        if (!heap || !out_cpu || !out_gpu) {
            return false;
        }
        uint32_t index = 0;
        if (!free_indices.empty()) {
            index = free_indices.back();
            free_indices.pop_back();
        } else if (cursor < capacity) {
            index = cursor++;
        } else {
            return false;
        }
        in_use[index] = true;
        *out_cpu = heap->GetCPUDescriptorHandleForHeapStart();
        out_cpu->ptr += static_cast<SIZE_T>(index) * increment;
        *out_gpu = heap->GetGPUDescriptorHandleForHeapStart();
        out_gpu->ptr += static_cast<UINT64>(index) * increment;
        if (out_index) {
            *out_index = index;
        }
        return true;
    }

    void Free(uint32_t index) {
        if (index >= capacity || !in_use[index]) {
            return;
        }
        in_use[index] = false;
        free_indices.push_back(index);
    }

    void Free(D3D12_CPU_DESCRIPTOR_HANDLE cpu) {
        if (!heap || increment == 0) {
            return;
        }
        const SIZE_T base = heap->GetCPUDescriptorHandleForHeapStart().ptr;
        if (cpu.ptr < base) {
            return;
        }
        const SIZE_T distance = cpu.ptr - base;
        if (distance % increment != 0) {
            return;
        }
        const SIZE_T index = distance / increment;
        if (index <= std::numeric_limits<uint32_t>::max()) {
            Free(static_cast<uint32_t>(index));
        }
    }

    static void AllocateCallback(
        ImGui_ImplDX12_InitInfo* info,
        D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
        D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu) {
        auto* state = static_cast<DescriptorHeapState*>(info->UserData);
        if (!state || !state->Allocate(out_cpu, out_gpu)) {
            *out_cpu = {};
            *out_gpu = {};
            LOG_ERROR("D3D12 ToolUI descriptor heap is exhausted");
        }
    }

    static void FreeCallback(ImGui_ImplDX12_InitInfo* info,
                             D3D12_CPU_DESCRIPTOR_HANDLE cpu,
                             D3D12_GPU_DESCRIPTOR_HANDLE) {
        auto* state = static_cast<DescriptorHeapState*>(info->UserData);
        if (state) {
            state->Free(cpu);
        }
    }

    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap;
    uint32_t increment = 0;
    uint32_t capacity = 0;
    uint32_t cursor = 0;
    std::vector<uint8_t> in_use;
    std::vector<uint32_t> free_indices;
};

D3D12ImGuiLayer::~D3D12ImGuiLayer() {
    Shutdown();
}

bool D3D12ImGuiLayer::Initialize(IWindow* window, IRHIDevice* device,
                                 IRHISwapchain* swapchain,
                                 const std::vector<std::string>& font_paths) {
    if (!window || !device || !swapchain ||
        device->GetBackend() != RHIBackend::D3D12) {
        return false;
    }
    ID3D12Device* native_device = GetD3D12NativeDevice(device);
    ID3D12CommandQueue* native_queue =
        GetD3D12NativeGraphicsQueue(device);
    const DXGI_FORMAT color_format =
        ToD3D12ImGuiFormat(swapchain->GetColorFormat());
    if (!native_device || !native_queue || color_format == DXGI_FORMAT_UNKNOWN) {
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

    constexpr uint32_t kDescriptorCapacity = 2048;
    descriptor_heap_state_ = std::make_unique<DescriptorHeapState>();
    if (!descriptor_heap_state_->Initialize(native_device,
                                            kDescriptorCapacity)) {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    ImGui_ImplDX12_InitInfo init_info{};
    init_info.Device = native_device;
    init_info.CommandQueue = native_queue;
    init_info.NumFramesInFlight =
        static_cast<int>(std::max(2u, swapchain->GetImageCount()));
    init_info.RTVFormat = color_format;
    init_info.DSVFormat = DXGI_FORMAT_UNKNOWN;
    init_info.UserData = descriptor_heap_state_.get();
    init_info.SrvDescriptorHeap = descriptor_heap_state_->heap.Get();
    init_info.SrvDescriptorAllocFn =
        &DescriptorHeapState::AllocateCallback;
    init_info.SrvDescriptorFreeFn = &DescriptorHeapState::FreeCallback;
    if (!ImGui_ImplDX12_Init(&init_info)) {
        descriptor_heap_state_.reset();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    device_ = device;
    initialized_ = true;
    LOG_INFO("D3D12 ToolUI initialized with {} shader-visible descriptors",
             kDescriptorCapacity);
    return true;
}

void D3D12ImGuiLayer::Shutdown() {
    if (!initialized_) {
        return;
    }
    for (const auto& [handle, binding] : image_textures_) {
        (void)handle;
        if (binding.descriptor_index != UINT32_MAX) {
            descriptor_heap_state_->Free(binding.descriptor_index);
        }
    }
    image_textures_.clear();
    frame_texture_reads_.clear();
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    descriptor_heap_state_.reset();
    device_ = nullptr;
    initialized_ = false;
}

void D3D12ImGuiLayer::BeginFrame() {
    if (!initialized_) {
        return;
    }
    frame_texture_reads_.clear();
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void D3D12ImGuiLayer::EndFrame() {
        if (initialized_)
            ImGui::Render();
}

void D3D12ImGuiLayer::Render(IRHICommandBuffer* command_buffer) {
    if (!initialized_ || !command_buffer) {
        return;
    }
    ID3D12GraphicsCommandList* native_command_list =
        GetD3D12NativeCommandList(command_buffer);
    if (!native_command_list) {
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
    ID3D12DescriptorHeap* heaps[] = {descriptor_heap_state_->heap.Get()};
    native_command_list->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(draw_data, native_command_list);
}

void D3D12ImGuiLayer::OnSwapchainRecreated(IRHISwapchain* swapchain) {
    // DXGI resize keeps the swapchain format and frame count stable. The
    // backend owns no per-backbuffer resources, so no reset is required.
    (void)swapchain;
}

void D3D12ImGuiLayer::SetNextWindowSize(float width, float height,
                                   ToolUICondition condition) {
        const ImGuiCond imgui_condition = condition == ToolUICondition::Always
                                              ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowSize(ImVec2(width, height), imgui_condition);
}

    void D3D12ImGuiLayer::SetNextWindowPosition(float x, float y,
                                           ToolUICondition condition) {
        const ImGuiCond imgui_condition = condition == ToolUICondition::Always
                                              ? ImGuiCond_Always
                                             : ImGuiCond_FirstUseEver;
    ImGui::SetNextWindowPos(ImVec2(x, y), imgui_condition);
}

float D3D12ImGuiLayer::GetDisplayWidth() const {
    return ImGui::GetIO().DisplaySize.x;
}

float D3D12ImGuiLayer::GetDisplayHeight() const {
    return ImGui::GetIO().DisplaySize.y;
}

float D3D12ImGuiLayer::GetContentRegionAvailableWidth() const {
    return ImGui::GetContentRegionAvail().x;
}

float D3D12ImGuiLayer::GetContentRegionAvailableHeight() const {
    return ImGui::GetContentRegionAvail().y;
}

bool D3D12ImGuiLayer::BeginWindow(std::string_view title) {
    const std::string title_string(title);
    return ImGui::Begin(title_string.c_str());
}

void D3D12ImGuiLayer::EndWindow() {
    ImGui::End();
}

bool D3D12ImGuiLayer::IsWindowFocused() const {
    return initialized_ && ImGui::IsWindowFocused();
}

bool D3D12ImGuiLayer::BeginMainMenuBar() {
    return ImGui::BeginMainMenuBar();
}

void D3D12ImGuiLayer::EndMainMenuBar() {
    ImGui::EndMainMenuBar();
}

bool D3D12ImGuiLayer::BeginMenu(std::string_view label, bool enabled) {
    const std::string label_string(label);
    return ImGui::BeginMenu(label_string.c_str(), enabled);
}

void D3D12ImGuiLayer::EndMenu() {
    ImGui::EndMenu();
}

bool D3D12ImGuiLayer::MenuItem(std::string_view label, std::string_view shortcut,
                          bool selected, bool enabled) {
    const std::string label_string(label);
    const std::string shortcut_string(shortcut);
    return ImGui::MenuItem(label_string.c_str(), shortcut_string.c_str(),
                           selected, enabled);
}

bool D3D12ImGuiLayer::BeginPopupContextItem(std::string_view popup_id) {
    const std::string id_string(popup_id);
    return initialized_ && ImGui::BeginPopupContextItem(
        popup_id.empty() ? nullptr : id_string.c_str());
}

bool D3D12ImGuiLayer::BeginPopupContextWindow(std::string_view popup_id) {
    const std::string id_string(popup_id);
    return initialized_ && ImGui::BeginPopupContextWindow(
        popup_id.empty() ? nullptr : id_string.c_str());
}

void D3D12ImGuiLayer::OpenPopup(std::string_view popup_id) {
    if (!initialized_ || popup_id.empty()) {
        return;
    }

    const std::string id_string(popup_id);
    ImGui::OpenPopup(id_string.c_str());
}

bool D3D12ImGuiLayer::BeginPopupModal(std::string_view popup_id) {
    if (!initialized_ || popup_id.empty()) {
        return false;
    }

    const std::string id_string(popup_id);
        return ImGui::BeginPopupModal(id_string.c_str(), nullptr,
                                      ImGuiWindowFlags_AlwaysAutoResize);
}

void D3D12ImGuiLayer::CloseCurrentPopup() {
    if (!initialized_) {
        return;
    }

    ImGui::CloseCurrentPopup();
}

void D3D12ImGuiLayer::EndPopup() {
    ImGui::EndPopup();
}

void D3D12ImGuiLayer::Text(std::string_view text) {
    if (text.empty()) {
        ImGui::TextUnformatted("");
        return;
    }
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
}

void D3D12ImGuiLayer::TextFormat(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    ImGui::TextV(format, arguments);
    va_end(arguments);
}

void D3D12ImGuiLayer::Separator() {
    ImGui::Separator();
}

void D3D12ImGuiLayer::SameLine() {
    ImGui::SameLine();
}

void D3D12ImGuiLayer::BeginDisabled(bool disabled) {
    ImGui::BeginDisabled(disabled);
}

void D3D12ImGuiLayer::EndDisabled() {
    ImGui::EndDisabled();
}

void D3D12ImGuiLayer::SetItemTooltip(std::string_view text) {
    const std::string text_string(text);
    ImGui::SetItemTooltip("%s", text_string.c_str());
}

bool D3D12ImGuiLayer::Checkbox(std::string_view label, bool* value) {
    const std::string label_string(label);
    return ImGui::Checkbox(label_string.c_str(), value);
}

bool D3D12ImGuiLayer::InputText(std::string_view label, std::string* value) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::InputText(label_string.c_str(), value);
}

    bool D3D12ImGuiLayer::InputFloat(std::string_view label, float* value, float step,
                                float step_fast, std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::InputFloat(label_string.c_str(), value, step, step_fast,
                             format_string.c_str());
}

bool D3D12ImGuiLayer::InputFloat3(std::string_view label, Vec3* value,
                             std::string_view format) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::InputFloat3(label_string.c_str(), &value->x,
                              format_string.c_str());
}

    bool D3D12ImGuiLayer::DragFloat(std::string_view label, float* value, float speed,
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

    bool D3D12ImGuiLayer::DragFloat3(std::string_view label, Vec3* value, float speed,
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

    bool D3D12ImGuiLayer::InputInt(std::string_view label, int* value, int step,
                              int step_fast) {
    if (!value) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::InputInt(label_string.c_str(), value, step, step_fast);
}

    bool D3D12ImGuiLayer::SliderInt(std::string_view label, int* value, int minimum,
                               int maximum) {
    const std::string label_string(label);
    return ImGui::SliderInt(label_string.c_str(), value, minimum, maximum);
}

bool D3D12ImGuiLayer::SliderFloat(std::string_view label, float* value,
                             float minimum, float maximum,
                             std::string_view format) {
    const std::string label_string(label);
    const std::string format_string(format);
    return ImGui::SliderFloat(label_string.c_str(), value, minimum, maximum,
                              format_string.c_str());
}

bool D3D12ImGuiLayer::SliderAngle(std::string_view label, float* radians,
                             float minimum_degrees, float maximum_degrees) {
    const std::string label_string(label);
    return ImGui::SliderAngle(label_string.c_str(), radians, minimum_degrees,
                              maximum_degrees);
}

bool D3D12ImGuiLayer::ColorEdit3(std::string_view label, Vec3* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit3(label_string.c_str(), &color->x);
}

bool D3D12ImGuiLayer::ColorEdit4(std::string_view label, Vec4* color) {
    if (!color) {
        return false;
    }
    const std::string label_string(label);
    return ImGui::ColorEdit4(label_string.c_str(), &color->x);
}

bool D3D12ImGuiLayer::Combo(std::string_view label, int* selected_index,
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

bool D3D12ImGuiLayer::Button(std::string_view label) {
    const std::string label_string(label);
    return ImGui::Button(label_string.c_str());
}

bool D3D12ImGuiLayer::Selectable(std::string_view label, bool selected) {
    const std::string label_string(label);
    return ImGui::Selectable(label_string.c_str(), selected);
}

    bool D3D12ImGuiLayer::CollapsingHeader(std::string_view label, bool default_open) {
    const std::string label_string(label);
    const ImGuiTreeNodeFlags flags =
        default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    return ImGui::CollapsingHeader(label_string.c_str(), flags);
}

bool D3D12ImGuiLayer::TreeNode(std::string_view label, bool default_open) {
    const std::string label_string(label);
    const ImGuiTreeNodeFlags flags =
        default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0;
    return ImGui::TreeNodeEx(label_string.c_str(), flags);
}

void D3D12ImGuiLayer::TreePop() {
    ImGui::TreePop();
}

    bool D3D12ImGuiLayer::BeginChild(std::string_view child_id, float width,
                                float height, bool border) {
    if (!initialized_) {
        return false;
    }

    const std::string id_string(child_id);
        return ImGui::BeginChild(id_string.c_str(), ImVec2(width, height),
                                 border ? ImGuiChildFlags_Borders
                                        : ImGuiChildFlags_None);
}

void D3D12ImGuiLayer::EndChild() {
    ImGui::EndChild();
}

bool D3D12ImGuiLayer::BeginTable(std::string_view table_id, int column_count) {
    if (!initialized_ || column_count <= 0) {
        return false;
    }

    const std::string id_string(table_id);
        return ImGui::BeginTable(id_string.c_str(), column_count,
                                 ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
            ImGuiTableFlags_Resizable);
}

void D3D12ImGuiLayer::TableSetupColumn(std::string_view label) {
    const std::string label_string(label);
    ImGui::TableSetupColumn(label_string.c_str());
}

void D3D12ImGuiLayer::TableHeadersRow() {
    ImGui::TableHeadersRow();
}

void D3D12ImGuiLayer::TableNextRow() {
    ImGui::TableNextRow();
}

bool D3D12ImGuiLayer::TableNextColumn() {
    return ImGui::TableNextColumn();
}

void D3D12ImGuiLayer::EndTable() {
    ImGui::EndTable();
}

bool D3D12ImGuiLayer::Image(TextureHandle texture, float width, float height,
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

    bool D3D12ImGuiLayer::Canvas(std::string_view item_id, float width, float height) {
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

    void D3D12ImGuiLayer::DrawLine(const Vec2& from, const Vec2& to, const Vec4& color,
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

void D3D12ImGuiLayer::DrawCircleFilled(const Vec2& center, float radius,
                                  const Vec4& color) {
    if (!initialized_ || radius <= 0.0f) {
        return;
    }
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(center.x, center.y), radius,
        ImGui::ColorConvertFloat4ToU32(
            ImVec4(color.x, color.y, color.z, color.w)));
}

bool D3D12ImGuiLayer::IsItemHovered() const {
    return initialized_ && ImGui::IsItemHovered();
}

bool D3D12ImGuiLayer::IsItemActive() const {
    return initialized_ && ImGui::IsItemActive();
}

bool D3D12ImGuiLayer::IsItemClicked(MouseButton button) const {
    return initialized_ && ImGui::IsItemClicked(ToImGuiMouseButton(button));
}

Vec2 D3D12ImGuiLayer::GetItemRectMin() const {
    const ImVec2 min = ImGui::GetItemRectMin();
    return Vec2(min.x, min.y);
}

Vec2 D3D12ImGuiLayer::GetItemRectMax() const {
    const ImVec2 max = ImGui::GetItemRectMax();
    return Vec2(max.x, max.y);
}

Vec2 D3D12ImGuiLayer::GetMousePosition() const {
    const ImVec2 position = ImGui::GetMousePos();
    return Vec2(position.x, position.y);
}

bool D3D12ImGuiLayer::BeginDragDropSource(std::string_view payload_type,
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

void D3D12ImGuiLayer::EndDragDropSource() {
    ImGui::EndDragDropSource();
}

bool D3D12ImGuiLayer::BeginDragDropTarget() {
    return initialized_ && ImGui::BeginDragDropTarget();
}

bool D3D12ImGuiLayer::BeginWindowDragDropTarget() {
    if (!initialized_) {
        return false;
    }

    ImGuiWindow* window = ImGui::GetCurrentWindowRead();
    if (!window || window->SkipItems) {
        return false;
    }
    return ImGui::BeginDragDropTargetCustom(window->InnerRect, window->ID);
}

bool D3D12ImGuiLayer::AcceptDragDropPayload(std::string_view payload_type,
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

void D3D12ImGuiLayer::EndDragDropTarget() {
    ImGui::EndDragDropTarget();
}

ImTextureID D3D12ImGuiLayer::ResolveImageTexture(TextureHandle texture) {
    if (!renderer_ || !device_ || !descriptor_heap_state_) {
        return ImTextureID_Invalid;
    }

    TextureBindingInfo binding_info;
    if (!renderer_->GetTextureBinding(texture, &binding_info) ||
        !binding_info.texture || !binding_info.sampler || binding_info.depth) {
        return ImTextureID_Invalid;
    }

    void* texture_key = binding_info.texture;
    TextureBinding& binding = image_textures_[texture];
    if (binding.texture_id != ImTextureID_Invalid &&
        binding.texture_key == texture_key) {
        return binding.texture_id;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    uint32_t descriptor_index = UINT32_MAX;
    if (!descriptor_heap_state_->Allocate(&cpu, &gpu, &descriptor_index)) {
        LOG_ERROR("D3D12 ToolUI descriptor heap is exhausted");
        return ImTextureID_Invalid;
    }
    if (!CopyD3D12TextureSRV(device_, binding_info.texture, cpu)) {
        descriptor_heap_state_->Free(descriptor_index);
        return ImTextureID_Invalid;
    }
    if (binding.descriptor_index != UINT32_MAX) {
        descriptor_heap_state_->Free(binding.descriptor_index);
    }
    binding.texture_id = static_cast<ImTextureID>(gpu.ptr);
    binding.texture_key = texture_key;
    binding.descriptor_index = descriptor_index;
    return binding.texture_id;
}

void D3D12ImGuiLayer::RecordFrameTextureRead(TextureHandle texture) {
    if (std::find(frame_texture_reads_.begin(), frame_texture_reads_.end(),
                  texture) == frame_texture_reads_.end()) {
        frame_texture_reads_.push_back(texture);
    }
}

bool D3D12ImGuiLayer::WantsKeyboardCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureKeyboard;
}

bool D3D12ImGuiLayer::WantsMouseCapture() const {
    return initialized_ && ImGui::GetIO().WantCaptureMouse;
}

std::unique_ptr<ToolUIBackend> CreateD3D12ToolUIBackend() {
    return std::make_unique<D3D12ImGuiLayer>();
}

}  // namespace leisure
