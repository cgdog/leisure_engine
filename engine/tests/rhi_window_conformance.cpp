#include <leisure/core/window.h>
#include <leisure/rhi/rhi_command_buffer.h>
#include <leisure/rhi/rhi_factory.h>
#include <leisure/rhi/rhi_sync.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {
namespace {

constexpr std::string_view kSummarySchema =
    "leisure.rhi_window_conformance.summary.v1";
constexpr uint64_t kFrameFenceTimeoutNs = 5'000'000'000ull;

struct Args {
    bool self_test = false;
    bool dry_run = false;
    std::filesystem::path artifact_dir;
    std::string backend_filter = "all";
    uint32_t width = 96;
    uint32_t height = 64;
};

struct BackendResult {
    std::string backend;
    std::string status = "failed";
    std::vector<std::string> messages;
    uint32_t window_width = 0;
    uint32_t window_height = 0;
    uint32_t swapchain_width = 0;
    uint32_t swapchain_height = 0;
    uint32_t swapchain_images = 0;
    bool capture_attempted = false;
    bool capture_supported = false;
    uint32_t capture_width = 0;
    uint32_t capture_height = 0;
    bool capture_has_pixels = false;
};

std::string EscapeJson(std::string_view value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (char ch : value) {
        switch (ch) {
            case '\\':
                escaped += "\\\\";
                break;
            case '"':
                escaped += "\\\"";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped.push_back(ch);
                break;
        }
    }
    return escaped;
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });
    return value;
}

std::optional<RHIBackend> ParseBackend(std::string_view value) {
    const std::string normalized = ToLower(std::string(value));
    if (normalized == "vulkan") {
        return RHIBackend::Vulkan;
    }
    if (normalized == "metal") {
        return RHIBackend::Metal;
    }
    if (normalized == "d3d12") {
        return RHIBackend::D3D12;
    }
    return std::nullopt;
}

std::vector<std::string> SplitCommaList(const std::string& value) {
    std::vector<std::string> parts;
    std::stringstream stream(value);
    std::string part;
    while (std::getline(stream, part, ',')) {
        if (!part.empty()) {
            parts.push_back(part);
        }
    }
    return parts;
}

std::vector<RHIBackend> SelectBackends(const std::string& filter) {
    if (filter == "all") {
        return GetSupportedRHIBackends();
    }

    std::vector<RHIBackend> backends;
    for (const std::string& part : SplitCommaList(filter)) {
        const std::optional<RHIBackend> backend = ParseBackend(part);
        if (backend && IsRHIBackendSupported(*backend)) {
            backends.push_back(*backend);
        }
    }
    return backends;
}

RHINativeSurface SurfaceFromWindow(const WindowNativeHandle& handle) {
    if (handle.type == WindowNativeHandleType::GLFW && handle.handle) {
        return RHINativeSurface{
            .type = RHINativeSurfaceType::GLFW,
            .handle = handle.handle,
        };
    }
    return {};
}

bool CaptureHasPixels(const RHISwapchainCapture& capture) {
    return capture.width > 0 && capture.height > 0 &&
           !capture.rgba8.empty() &&
           capture.rgba8.size() ==
               static_cast<size_t>(capture.width) * capture.height * 4u;
}

bool IsSrgbPresentationFormat(RHIFormat format) {
    return format == RHIFormat::R8G8B8A8_SRGB ||
           format == RHIFormat::B8G8R8A8_SRGB;
}

BackendResult PlannedBackendResult(RHIBackend backend,
                                   uint32_t width,
                                   uint32_t height) {
    BackendResult result;
    result.backend = GetRHIBackendName(backend);
    result.status = "planned";
    result.window_width = width;
    result.window_height = height;
    result.messages = {
        "dry-run: would create a window",
        "dry-run: would initialize a presentation-enabled RHI device",
        "dry-run: would initialize a typed native-surface swapchain",
        "dry-run: would acquire, clear, capture-if-supported, and present",
    };
    return result;
}

BackendResult RunBackend(RHIBackend backend, uint32_t width, uint32_t height) {
    BackendResult result;
    result.backend = GetRHIBackendName(backend);
    result.window_width = width;
    result.window_height = height;

    WindowConfig window_config;
    window_config.title =
        "leisure_rhi_window_conformance_" + result.backend;
    window_config.width = static_cast<int>(width);
    window_config.height = static_cast<int>(height);
    window_config.resizable = false;

    auto window = CreatePlatformWindow(window_config);
    if (!window || !window->Initialize()) {
        result.messages.push_back("failed to initialize platform window");
        return result;
    }
    window->Update();

    RHIDeviceConfig device_config;
    device_config.backend = backend;
    device_config.application_name = "leisure_rhi_window_conformance";
    device_config.enable_debug_validation = false;
    device_config.enable_presentation = true;
    if (backend == RHIBackend::D3D12) {
        const char* adapter = std::getenv("LEISURE_D3D12_ADAPTER");
        if (adapter &&
            (std::string_view(adapter) == "warp" ||
             std::string_view(adapter) == "software")) {
            device_config.adapter_preference =
                RHIAdapterPreference::Software;
        }
    }

    auto device = CreateRHIDevice(device_config);
    if (!device || !device->Initialize()) {
        result.messages.push_back(
            "failed to initialize presentation-enabled RHI device");
        return result;
    }

    const RHINativeSurface surface =
        SurfaceFromWindow(window->GetNativeHandle());
    if (!surface.IsValid()) {
        result.messages.push_back("window did not expose a valid RHI surface");
        return result;
    }

    auto swapchain = CreateRHISwapchain(backend);
    if (!swapchain) {
        result.messages.push_back("failed to create swapchain object");
        return result;
    }

    SwapchainConfig swapchain_config;
    swapchain_config.width =
        static_cast<uint32_t>(std::max(1, window->GetFramebufferWidth()));
    swapchain_config.height =
        static_cast<uint32_t>(std::max(1, window->GetFramebufferHeight()));
    swapchain_config.max_frames_in_flight = 2;
    swapchain_config.presentation_policy =
        PresentationPolicy::UncappedAllowTearing;
    if (!swapchain->Initialize(device.get(), surface, swapchain_config)) {
        result.messages.push_back("failed to initialize swapchain");
        return result;
    }
    if (!IsSrgbPresentationFormat(swapchain->GetColorFormat())) {
        result.messages.push_back(
            "swapchain does not expose the canonical sRGB presentation format");
        return result;
    }

    result.swapchain_width = swapchain->GetWidth();
    result.swapchain_height = swapchain->GetHeight();
    result.swapchain_images = swapchain->GetImageCount();

    auto fence = device->CreateTimelineFence(0);
    auto* queue = device->GetQueue(RHIQueueType::Graphics);
    auto command_buffer = device->CreateCommandBuffer();
    if (!queue || !fence || !command_buffer) {
        result.messages.push_back("failed to create frame sync objects");
        return result;
    }

    RHIAcquiredImage acquired_image;
    if (!swapchain->AcquireNextImage(&acquired_image)) {
        result.messages.push_back("failed to acquire swapchain image");
        return result;
    }
    const uint32_t image_index = acquired_image.image_index;

    command_buffer->Reset();
    if (!command_buffer->Begin()) {
        result.messages.push_back("failed to begin command buffer");
        return result;
    }
    RHIBackbufferBarrier to_color;
    to_color.swapchain = swapchain.get();
    to_color.image_index = image_index;
    to_color.before_state = RHITextureState::Present;
    to_color.after_state = RHITextureState::ColorAttachment;
    if (!command_buffer->ResourceBarrier({}, {}, {to_color})) {
        result.messages.push_back("failed to transition backbuffer to color");
        return result;
    }
    const RHIAttachmentOps color_ops =
        RHIAttachmentOps::ClearColorStore(0.20f, 0.35f, 0.65f, 1.0f);
    if (!command_buffer->BeginSwapchainRendering(
            swapchain.get(), image_index, color_ops, false)) {
        result.messages.push_back("failed to begin swapchain rendering");
        return result;
    }
    if (!command_buffer->EndSwapchainRendering(
            swapchain.get(), image_index)) {
        result.messages.push_back("failed to end swapchain rendering");
        return result;
    }
    RHIBackbufferBarrier to_present;
    to_present.swapchain = swapchain.get();
    to_present.image_index = image_index;
    to_present.before_state = RHITextureState::ColorAttachment;
    to_present.after_state = RHITextureState::Present;
    if (!command_buffer->ResourceBarrier({}, {}, {to_present})) {
        result.messages.push_back("failed to transition backbuffer to present");
        return result;
    }
    auto staged = command_buffer->RecordImageReadback(
        {.swapchain = swapchain.get(), .image_index = image_index});
    if (!command_buffer->End()) {
        result.messages.push_back("failed to end command buffer");
        return result;
    }
    if (!queue->Submit({
            .command_buffers = {command_buffer.get()},
            .signal_fences = {{fence.get(), 1}},
            .present_token = acquired_image.present_token.get(),
        })) {
        result.messages.push_back("failed to submit command buffer");
        return result;
    }
    if (!fence->Wait(1, kFrameFenceTimeoutNs)) {
        result.messages.push_back("timed out waiting for frame fence");
        return result;
    }

    const RHIBackendCapabilities capabilities = device->GetCapabilities();
    result.capture_supported = capabilities.supports_swapchain_capture;
    if (result.capture_supported) {
        result.capture_attempted = true;
        RHISwapchainCapture capture;
        if (!swapchain->CaptureImage(image_index, &capture)) {
            result.messages.push_back("swapchain capture failed");
            return result;
        }
        result.capture_width = capture.width;
        result.capture_height = capture.height;
        result.capture_has_pixels = CaptureHasPixels(capture);
        if (!result.capture_has_pixels) {
            result.messages.push_back("swapchain capture returned no pixels");
            return result;
        }
        if (backend != RHIBackend::Metal) {
            RHISwapchainCapture deferred;
            if (!staged || !staged->Read(deferred) ||
                deferred.width != capture.width || deferred.height != capture.height ||
                deferred.rgba8 != capture.rgba8) {
                result.messages.push_back("recorded copy differs from same-frame capture");
                return result;
            }
            result.messages.push_back("recorded and synchronous swapchain bytes match");
        }
    }

    if (!swapchain->Present(std::move(acquired_image))) {
        result.messages.push_back("failed to present swapchain image");
        return result;
    }

    device->WaitIdle();
    result.status = "passed";
    result.messages.push_back("window/swapchain acquire-clear-present passed");
    return result;
}

bool WriteSummary(const std::filesystem::path& artifact_dir,
                  std::string_view mode,
                  const std::vector<BackendResult>& results) {
    if (artifact_dir.empty()) {
        return true;
    }

    std::error_code error;
    std::filesystem::create_directories(artifact_dir, error);
    if (error) {
        std::cerr << "failed to create artifact dir '"
                  << artifact_dir.string() << "': " << error.message()
                  << "\n";
        return false;
    }

    const std::filesystem::path summary_path = artifact_dir / "summary.json";
    std::ofstream out(summary_path);
    if (!out) {
        std::cerr << "failed to write summary '" << summary_path.string()
                  << "'\n";
        return false;
    }

    out << "{\n";
    out << "  \"schema\": \"" << kSummarySchema << "\",\n";
    out << "  \"mode\": \"" << EscapeJson(mode) << "\",\n";
    out << "  \"total\": " << results.size() << ",\n";
    out << "  \"results\": [\n";
    for (size_t index = 0; index < results.size(); ++index) {
        const BackendResult& result = results[index];
        if (index > 0) {
            out << ",\n";
        }
        out << "    {\n";
        out << "      \"backend\": \"" << EscapeJson(result.backend)
            << "\",\n";
        out << "      \"status\": \"" << EscapeJson(result.status)
            << "\",\n";
        out << "      \"window_width\": " << result.window_width << ",\n";
        out << "      \"window_height\": " << result.window_height << ",\n";
        out << "      \"swapchain_width\": " << result.swapchain_width
            << ",\n";
        out << "      \"swapchain_height\": " << result.swapchain_height
            << ",\n";
        out << "      \"swapchain_images\": " << result.swapchain_images
            << ",\n";
        out << "      \"capture_supported\": "
            << (result.capture_supported ? "true" : "false") << ",\n";
        out << "      \"capture_attempted\": "
            << (result.capture_attempted ? "true" : "false") << ",\n";
        out << "      \"capture_width\": " << result.capture_width << ",\n";
        out << "      \"capture_height\": " << result.capture_height
            << ",\n";
        out << "      \"capture_has_pixels\": "
            << (result.capture_has_pixels ? "true" : "false") << ",\n";
        out << "      \"messages\": [";
        for (size_t message_index = 0;
             message_index < result.messages.size(); ++message_index) {
            if (message_index > 0) {
                out << ", ";
            }
            out << "\"" << EscapeJson(result.messages[message_index])
                << "\"";
        }
        out << "]\n";
        out << "    }";
    }
    out << "\n  ]\n";
    out << "}\n";
    return true;
}

bool ParseArgs(int argc, char** argv, Args* out_args) {
    Args args;
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg(argv[index]);
        if (arg == "--self-test") {
            args.self_test = true;
        } else if (arg == "--dry-run") {
            args.dry_run = true;
        } else if (arg == "--artifact-dir" && index + 1 < argc) {
            args.artifact_dir = argv[++index];
        } else if (arg == "--backend" && index + 1 < argc) {
            args.backend_filter = argv[++index];
        } else if (arg == "--width" && index + 1 < argc) {
            args.width = static_cast<uint32_t>(
                std::max(1, std::stoi(argv[++index])));
        } else if (arg == "--height" && index + 1 < argc) {
            args.height = static_cast<uint32_t>(
                std::max(1, std::stoi(argv[++index])));
        } else {
            std::cerr << "unknown or incomplete argument: " << arg << "\n";
            return false;
        }
    }
    *out_args = args;
    return true;
}

int RunSelfTest() {
    if (!ParseBackend("Vulkan") || ParseBackend("bogus")) {
        std::cerr << "self-test failed: backend parser\n";
        return 1;
    }
    if (EscapeJson("a\"b\\c\n") != "a\\\"b\\\\c\\n") {
        std::cerr << "self-test failed: JSON escaping\n";
        return 1;
    }

    const std::vector<RHIBackend> backends = SelectBackends("all");
    std::vector<BackendResult> results;
    for (RHIBackend backend : backends) {
        results.push_back(PlannedBackendResult(backend, 16, 16));
    }

    const std::filesystem::path artifact_dir =
        std::filesystem::temp_directory_path() /
        "leisure_rhi_window_conformance_self_test";
    std::filesystem::remove_all(artifact_dir);
    if (!WriteSummary(artifact_dir, "self-test", results)) {
        std::cerr << "self-test failed: write summary\n";
        return 1;
    }
    const std::filesystem::path summary_path = artifact_dir / "summary.json";
    std::ifstream summary(summary_path);
    const std::string text((std::istreambuf_iterator<char>(summary)),
                           std::istreambuf_iterator<char>());
    summary.close();
    std::filesystem::remove_all(artifact_dir);
    if (text.find(kSummarySchema) == std::string::npos ||
        text.find("\"mode\": \"self-test\"") == std::string::npos) {
        std::cerr << "self-test failed: summary schema\n";
        return 1;
    }
    std::cout << "self-test passed\n";
    return 0;
}

int Main(int argc, char** argv) {
    Args args;
    if (!ParseArgs(argc, argv, &args)) {
        return 2;
    }
    if (args.self_test) {
        return RunSelfTest();
    }

    const std::vector<RHIBackend> backends = SelectBackends(
        args.backend_filter);
    if (backends.empty()) {
        std::cerr << "no supported RHI backends selected by --backend "
                  << args.backend_filter << "\n";
        return 1;
    }

    std::vector<BackendResult> results;
    for (RHIBackend backend : backends) {
        if (args.dry_run) {
            results.push_back(
                PlannedBackendResult(backend, args.width, args.height));
        } else {
            results.push_back(RunBackend(backend, args.width, args.height));
        }
    }

    if (!WriteSummary(
            args.artifact_dir, args.dry_run ? "dry-run" : "window", results)) {
        return 1;
    }

    if (args.dry_run) {
        std::cout << "validated RHI window conformance command contract\n";
        return 0;
    }

    bool failed = false;
    for (const BackendResult& result : results) {
        if (result.status != "passed") {
            failed = true;
            std::cerr << result.backend << " failed\n";
            for (const std::string& message : result.messages) {
                std::cerr << "  " << message << "\n";
            }
        }
    }
    return failed ? 1 : 0;
}

}  // namespace
}  // namespace leisure

int main(int argc, char** argv) {
    return leisure::Main(argc, argv);
}
