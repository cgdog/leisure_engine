#pragma once

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <leisure/core/engine.h>

namespace leisure::examples {

struct ExampleRuntimeOptions {
    bool valid = true;
    std::string error_message;
    bool fixed_frame_mode = false;
    uint64_t target_frame = 1;
    bool use_fixed_delta_time = false;
    float fixed_delta_time = 1.0f / 60.0f;
    bool has_seed = false;
    uint32_t seed = 0;
    std::string screenshot_path;
    std::string perf_report_path;
    bool exit_after_screenshot = false;
    bool has_graphics_backend = false;
    RHIBackend graphics_backend = GetPlatformDefaultRHIBackend();
    bool has_gpu_preference = false;
    RHIAdapterPreference gpu_preference = kDefaultRHIAdapterPreference;
    bool has_gpu_index = false;
    uint32_t gpu_index = 0;
    std::vector<std::string> positional_args;
};

namespace detail {

inline bool StartsWith(const std::string& value, const char* prefix) {
    const std::string prefix_text(prefix);
    return value.size() >= prefix_text.size() &&
           value.compare(0, prefix_text.size(), prefix_text) == 0;
}

inline bool ParseUnsigned(const std::string& value, uint64_t* out_value) {
    if (!out_value || value.empty()) {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed =
        std::strtoull(value.c_str(), &end, 10);
    if (errno != 0 || end == value.c_str() || *end != '\0') {
        return false;
    }

    *out_value = static_cast<uint64_t>(parsed);
    return true;
}

inline bool ParseFloat(const std::string& value, float* out_value) {
    if (!out_value || value.empty()) {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const float parsed = std::strtof(value.c_str(), &end);
    if (errno != 0 || end == value.c_str() || *end != '\0') {
        return false;
    }

    *out_value = parsed;
    return true;
}

inline bool ParseGraphicsBackend(const std::string& value,
                                 RHIBackend* out_backend) {
    if (!out_backend) {
        return false;
    }

    std::string normalized = value;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });
    if (normalized == "vulkan") {
        *out_backend = RHIBackend::Vulkan;
        return true;
    }
    if (normalized == "d3d12") {
        *out_backend = RHIBackend::D3D12;
        return true;
    }
    if (normalized == "metal") {
        *out_backend = RHIBackend::Metal;
        return true;
    }
    if (normalized == "webgpu") {
        *out_backend = RHIBackend::WebGPU;
        return true;
    }
    return false;
}

inline bool ParseGpuPreference(const std::string& value,
                               RHIAdapterPreference* out_preference) {
    if (!out_preference) {
        return false;
    }
    std::string normalized = value;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char ch) {
                       return static_cast<char>(std::tolower(ch));
                   });
    if (normalized == "high-performance") {
        *out_preference = RHIAdapterPreference::HighPerformance;
        return true;
    }
    if (normalized == "default") {
        *out_preference = RHIAdapterPreference::Default;
        return true;
    }
    if (normalized == "minimum-power") {
        *out_preference = RHIAdapterPreference::MinimumPower;
        return true;
    }
    if (normalized == "software") {
        *out_preference = RHIAdapterPreference::Software;
        return true;
    }
    return false;
}

inline std::string JsonEscape(const std::string& value) {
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
            case '\b':
                escaped += "\\b";
                break;
            case '\f':
                escaped += "\\f";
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
                escaped += ch;
                break;
        }
    }
    return escaped;
}

inline bool ConsumeOptionValue(
    int argc, char* argv[], int* index, const std::string& arg,
    const char* option_name, std::string* out_value,
    ExampleRuntimeOptions* options) {
    const std::string prefix = std::string(option_name) + "=";
    if (StartsWith(arg, prefix.c_str())) {
        *out_value = arg.substr(prefix.size());
        return true;
    }

    if (arg == option_name) {
        if (*index + 1 >= argc) {
            options->valid = false;
            options->error_message =
                std::string("Missing value for ") + option_name;
            return false;
        }
        *out_value = argv[++(*index)];
        return true;
    }

    return false;
}

}  // namespace detail

inline ExampleRuntimeOptions ParseExampleRuntimeOptions(
    int argc, char* argv[]) {
    ExampleRuntimeOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        std::string value;

        if (arg == "--exit-after-screenshot") {
            options.exit_after_screenshot = true;
            continue;
        }

        if (detail::ConsumeOptionValue(argc, argv, &i, arg,
                                       "--graphics-backend", &value,
                                       &options)) {
            if (!options.valid) {
                return options;
            }
            if (!detail::ParseGraphicsBackend(value,
                                              &options.graphics_backend)) {
                options.valid = false;
                options.error_message =
                    "Invalid --graphics-backend value '" + value +
                    "' (expected vulkan, d3d12, metal, or webgpu)";
                return options;
            }
            options.has_graphics_backend = true;
            continue;
        }

        if (detail::ConsumeOptionValue(argc, argv, &i, arg,
                                       "--gpu-preference", &value,
                                       &options)) {
            if (!options.valid) {
                return options;
            }
            if (!detail::ParseGpuPreference(value,
                                            &options.gpu_preference)) {
                options.valid = false;
                options.error_message =
                    "Invalid --gpu-preference value '" + value +
                    "' (expected default, high-performance, minimum-power, "
                    "or software)";
                return options;
            }
            options.has_gpu_preference = true;
            continue;
        }

        if (detail::ConsumeOptionValue(argc, argv, &i, arg,
                                       "--gpu-index", &value, &options)) {
            if (!options.valid) {
                return options;
            }
            uint64_t gpu_index = 0;
            if (!detail::ParseUnsigned(value, &gpu_index) ||
                gpu_index > std::numeric_limits<uint32_t>::max()) {
                options.valid = false;
                options.error_message = "Invalid --gpu-index value";
                return options;
            }
            options.gpu_index = static_cast<uint32_t>(gpu_index);
            options.has_gpu_index = true;
            continue;
        }

        if (arg == "--fixed-frame") {
            options.fixed_frame_mode = true;
            options.use_fixed_delta_time = true;
            if (i + 1 < argc) {
                uint64_t frame = 0;
                if (detail::ParseUnsigned(argv[i + 1], &frame)) {
                    options.target_frame = frame;
                    ++i;
                }
            }
            if (options.target_frame == 0) {
                options.valid = false;
                options.error_message = "--fixed-frame must be at least 1";
                return options;
            }
            continue;
        }

        if (detail::StartsWith(arg, "--fixed-frame=")) {
            options.fixed_frame_mode = true;
            options.use_fixed_delta_time = true;
            const std::string frame_text = arg.substr(
                std::string("--fixed-frame=").size());
            uint64_t frame = 0;
            if (!detail::ParseUnsigned(frame_text, &frame) || frame == 0) {
                options.valid = false;
                options.error_message = "Invalid --fixed-frame value";
                return options;
            }
            options.target_frame = frame;
            continue;
        }

        if (detail::ConsumeOptionValue(
                argc, argv, &i, arg, "--fixed-dt", &value, &options)) {
            if (!options.valid) {
                return options;
            }
            float fixed_dt = 0.0f;
            if (!detail::ParseFloat(value, &fixed_dt) || fixed_dt <= 0.0f) {
                options.valid = false;
                options.error_message = "Invalid --fixed-dt value";
                return options;
            }
            options.fixed_delta_time = fixed_dt;
            options.use_fixed_delta_time = true;
            continue;
        }

        if (detail::ConsumeOptionValue(
                argc, argv, &i, arg, "--seed", &value, &options)) {
            if (!options.valid) {
                return options;
            }
            uint64_t seed = 0;
            if (!detail::ParseUnsigned(value, &seed) ||
                seed > std::numeric_limits<uint32_t>::max()) {
                options.valid = false;
                options.error_message = "Invalid --seed value";
                return options;
            }
            options.seed = static_cast<uint32_t>(seed);
            options.has_seed = true;
            continue;
        }

        if (detail::ConsumeOptionValue(
                argc, argv, &i, arg, "--screenshot", &value, &options)) {
            if (!options.valid) {
                return options;
            }
            if (value.empty()) {
                options.valid = false;
                options.error_message = "Invalid --screenshot value";
                return options;
            }
            options.screenshot_path = value;
            continue;
        }

        if (detail::ConsumeOptionValue(
                argc, argv, &i, arg, "--perf-report", &value, &options)) {
            if (!options.valid) {
                return options;
            }
            if (value.empty()) {
                options.valid = false;
                options.error_message = "Invalid --perf-report value";
                return options;
            }
            options.perf_report_path = value;
            continue;
        }

        options.positional_args.push_back(arg);
    }

    return options;
}

inline void ApplyExampleRuntimeOptions(const ExampleRuntimeOptions& options,
                                       EngineConfig* config) {
    if (!config) {
        return;
    }
    if (options.has_graphics_backend) {
        config->graphics_backend = options.graphics_backend;
    }
    if (options.has_gpu_preference) {
        config->graphics_adapter_preference = options.gpu_preference;
    }
    if (options.has_gpu_index) {
        config->graphics_adapter_index = options.gpu_index;
    }
    // Explicit reports include sparse platform-call correlation; normal
    // examples preserve the caller's diagnostic configuration.
    if (!options.perf_report_path.empty()) {
        config->platform_event_diagnostic_threshold_ms = 50.0;
    }
}

class ExampleRuntime {
public:
    explicit ExampleRuntime(ExampleRuntimeOptions options)
        : options_(std::move(options)) {}

    const ExampleRuntimeOptions& Options() const { return options_; }

    float DeltaTime(float real_delta_time) const {
        return options_.use_fixed_delta_time ?
            options_.fixed_delta_time : real_delta_time;
    }

    uint64_t FrameCount() const { return frame_count_; }

    bool WritePerformanceReport(
        const Engine& engine, std::string* error_message = nullptr) const {
        if (options_.perf_report_path.empty()) {
            return true;
        }

        const PerformanceStats* stats = engine.GetPerformanceStats();
        if (!stats) {
            if (error_message) {
                *error_message =
                    "PerformanceStats is disabled for this example";
            }
            return false;
        }

        std::error_code error;
        const std::filesystem::path report_path(options_.perf_report_path);
        if (report_path.has_parent_path()) {
            std::filesystem::create_directories(
                report_path.parent_path(), error);
            if (error) {
                if (error_message) {
                    *error_message = "Failed to create perf report directory: " +
                        error.message();
                }
                return false;
            }
        }

        std::ofstream output(report_path);
        if (!output) {
            if (error_message) {
                *error_message =
                    "Failed to open perf report: " + report_path.string();
            }
            return false;
        }

        const PerformanceSnapshot& snapshot = stats->GetSnapshot();
        double cpu_pass_total_time_ms = 0.0;
        double cpu_pass_max_time_ms = 0.0;
        for (const PerformancePassTiming& pass :
             snapshot.render_graph_pass_timings) {
            cpu_pass_total_time_ms += pass.cpu_time_ms;
            cpu_pass_max_time_ms =
                std::max(cpu_pass_max_time_ms, pass.cpu_time_ms);
        }
        double gpu_pass_total_time_ms = 0.0;
        double gpu_pass_max_time_ms = 0.0;
        for (const PerformanceGpuPassTiming& pass :
             snapshot.render_graph_gpu_pass_timings) {
            gpu_pass_total_time_ms += pass.gpu_time_ms;
            gpu_pass_max_time_ms =
                std::max(gpu_pass_max_time_ms, pass.gpu_time_ms);
        }
        double cpu_scope_total_time_ms = 0.0;
        double cpu_scope_max_time_ms = 0.0;
        for (const PerformanceCpuScopeTiming& scope :
             snapshot.cpu_scope_timings) {
            cpu_scope_total_time_ms += scope.cpu_time_ms;
            cpu_scope_max_time_ms =
                std::max(cpu_scope_max_time_ms, scope.cpu_time_ms);
        }

        output << std::fixed << std::setprecision(4);
        output << "{\n";
        output << "  \"schema_version\": 8,\n";
        output << "  \"frames\": " << frame_count_ << ",\n";
        output << "  \"fixed_frame_mode\": "
               << (options_.fixed_frame_mode ? "true" : "false") << ",\n";
        output << "  \"target_frame\": " << options_.target_frame << ",\n";
        output << "  \"fixed_delta_time\": "
               << options_.fixed_delta_time << ",\n";
        output << "  \"screenshot\": \""
               << detail::JsonEscape(options_.screenshot_path) << "\",\n";
        output << "  \"rhi_backend\": \""
               << detail::JsonEscape(snapshot.rhi_backend_name) << "\",\n";
        const auto* renderer = engine.GetRenderer();
        output << "  \"rhi_device\": \""
               << detail::JsonEscape(renderer ? renderer->GetDeviceName() : "")
               << "\",\n";
        output << "  \"render_width\": "
               << (renderer ? renderer->GetRenderWidth() : 0) << ",\n";
        output << "  \"render_height\": "
               << (renderer ? renderer->GetRenderHeight() : 0) << ",\n";
        output << "  \"fps\": " << snapshot.fps << ",\n";
        output << "  \"frame_time_ms\": " << snapshot.frame_time_ms << ",\n";
        output << "  \"raw_frame_time_ms\": "
               << snapshot.raw_frame_time_ms << ",\n";
        output << "  \"cpu_frame_time_ms\": "
               << snapshot.cpu_frame_time_ms << ",\n";
        output << "  \"draw_calls\": " << snapshot.draw_calls << ",\n";
        output << "  \"triangles\": " << snapshot.triangles << ",\n";
        output << "  \"scene_draw_calls\": "
               << snapshot.scene_draw_calls << ",\n";
        output << "  \"scene_triangles\": "
               << snapshot.scene_triangles << ",\n";
        output << "  \"ui_draw_calls\": "
               << snapshot.ui_draw_calls << ",\n";
        output << "  \"ui_triangles\": " << snapshot.ui_triangles << ",\n";
        output << "  \"other_draw_calls\": "
               << snapshot.other_draw_calls << ",\n";
        output << "  \"other_triangles\": "
               << snapshot.other_triangles << ",\n";
        output << "  \"memory\": {\n";
        output << "    \"cpu\": {\n";
        output << "      \"process_metrics_available\": "
               << (snapshot.cpu_memory.process_metrics_available ? "true"
                                                                  : "false")
               << ",\n";
        output << "      \"process_resident_bytes\": "
               << snapshot.cpu_memory.process_resident_bytes << ",\n";
        output << "      \"process_private_bytes\": "
               << snapshot.cpu_memory.process_private_bytes << ",\n";
        output << "      \"tracked_live_bytes\": "
               << snapshot.cpu_memory.tracked_live_bytes << ",\n";
        output << "      \"tracked_peak_bytes\": "
               << snapshot.cpu_memory.tracked_peak_bytes << ",\n";
        output << "      \"tracked_live_allocations\": "
               << snapshot.cpu_memory.tracked_live_allocations << ",\n";
        output << "      \"tracked_total_allocations\": "
               << snapshot.cpu_memory.tracked_total_allocations << "\n";
        output << "    },\n";
        output << "    \"gpu\": {\n";
        output << "      \"available\": "
               << (snapshot.gpu_memory.available ? "true" : "false")
               << ",\n";
        output << "      \"allocator_details_available\": "
               << (snapshot.gpu_memory.allocator_details_available ? "true"
                                                                    : "false")
               << ",\n";
        output << "      \"usage_bytes\": "
               << snapshot.gpu_memory.usage_bytes << ",\n";
        output << "      \"budget_bytes\": "
               << snapshot.gpu_memory.budget_bytes << ",\n";
        output << "      \"allocator_block_bytes\": "
               << snapshot.gpu_memory.allocator_block_bytes << ",\n";
        output << "      \"allocator_allocation_bytes\": "
               << snapshot.gpu_memory.allocator_allocation_bytes << ",\n";
        output << "      \"allocation_count\": "
               << snapshot.gpu_memory.allocation_count << ",\n";
        output << "      \"block_count\": "
               << snapshot.gpu_memory.block_count << "\n";
        output << "    }\n";
        output << "  },\n";
        output << "  \"render_graph_profile_summary\": {\n";
        output << "    \"cpu_pass_count\": "
               << snapshot.render_graph_pass_timings.size() << ",\n";
        output << "    \"cpu_total_time_ms\": "
               << cpu_pass_total_time_ms << ",\n";
        output << "    \"cpu_max_time_ms\": "
               << cpu_pass_max_time_ms << ",\n";
        output << "    \"gpu_pass_count\": "
               << snapshot.render_graph_gpu_pass_timings.size() << ",\n";
        output << "    \"gpu_total_time_ms\": "
               << gpu_pass_total_time_ms << ",\n";
        output << "    \"gpu_max_time_ms\": "
               << gpu_pass_max_time_ms << ",\n";
        output << "    \"gpu_timing_available\": "
               << (snapshot.render_graph_gpu_pass_timings.empty() ?
                      "false" : "true") << "\n";
        output << "  },\n";
        output << "  \"render_graph_passes\": [\n";
        for (std::size_t i = 0;
             i < snapshot.render_graph_pass_timings.size(); ++i) {
            const PerformancePassTiming& pass =
                snapshot.render_graph_pass_timings[i];
            output << "    {\n";
            output << "      \"name\": \""
                   << detail::JsonEscape(pass.pass_name) << "\",\n";
            output << "      \"profiling_label\": \""
                   << detail::JsonEscape(pass.profiling_label) << "\",\n";
            output << "      \"order\": " << pass.pass_order << ",\n";
            output << "      \"index\": " << pass.pass_index << ",\n";
            output << "      \"cpu_time_ms\": " << pass.cpu_time_ms << ",\n";
            output << "      \"draw_calls\": " << pass.draw_calls << ",\n";
            output << "      \"triangles\": " << pass.triangles << "\n";
            output << "    }";
            if (i + 1 < snapshot.render_graph_pass_timings.size()) {
                output << ",";
            }
            output << "\n";
        }
        output << "  ],\n";
        output << "  \"render_graph_gpu_passes\": [\n";
        for (std::size_t i = 0;
             i < snapshot.render_graph_gpu_pass_timings.size(); ++i) {
            const PerformanceGpuPassTiming& pass =
                snapshot.render_graph_gpu_pass_timings[i];
            output << "    {\n";
            output << "      \"name\": \""
                   << detail::JsonEscape(pass.pass_name) << "\",\n";
            output << "      \"profiling_label\": \""
                   << detail::JsonEscape(pass.profiling_label) << "\",\n";
            output << "      \"order\": " << pass.pass_order << ",\n";
            output << "      \"index\": " << pass.pass_index << ",\n";
            output << "      \"gpu_time_ms\": " << pass.gpu_time_ms << "\n";
            output << "    }";
            if (i + 1 < snapshot.render_graph_gpu_pass_timings.size()) {
                output << ",";
            }
            output << "\n";
        }
        output << "  ],\n";
        output << "  \"cpu_scope_profile_summary\": {\n";
        output << "    \"scope_count\": "
               << snapshot.cpu_scope_timings.size() << ",\n";
        output << "    \"total_time_ms\": "
               << cpu_scope_total_time_ms << ",\n";
        output << "    \"max_time_ms\": "
               << cpu_scope_max_time_ms << "\n";
        output << "  },\n";
        output << "  \"cpu_scopes\": [\n";
        for (std::size_t i = 0;
             i < snapshot.cpu_scope_timings.size(); ++i) {
            const PerformanceCpuScopeTiming& scope =
                snapshot.cpu_scope_timings[i];
            output << "    {\n";
            output << "      \"name\": \""
                   << detail::JsonEscape(scope.scope_name) << "\",\n";
            output << "      \"category\": \""
                   << detail::JsonEscape(scope.category) << "\",\n";
            output << "      \"depth\": " << scope.depth << ",\n";
            output << "      \"cpu_time_ms\": " << scope.cpu_time_ms << "\n";
            output << "    }";
            if (i + 1 < snapshot.cpu_scope_timings.size()) {
                output << ",";
            }
            output << "\n";
        }
        output << "  ],\n";
        const RenderGraphTransientPoolTelemetry transient_pool =
            engine.GetRenderer() ?
                engine.GetRenderer()->GetRenderGraphTransientPoolTelemetry() :
                RenderGraphTransientPoolTelemetry{};
        output << "  \"render_graph_transient_pool\": {\n";
        output << "    \"texture_budget_bytes\": "
               << transient_pool.policy.texture_budget_bytes << ",\n";
        output << "    \"buffer_budget_bytes\": "
               << transient_pool.policy.buffer_budget_bytes << ",\n";
        output << "    \"max_idle_releases\": "
               << transient_pool.policy.max_idle_releases << ",\n";
        output << "    \"enable_oversized_texture_reuse\": "
               << (transient_pool.policy.enable_oversized_texture_reuse ?
                      "true" : "false") << ",\n";
        output << "    \"max_texture_reuse_waste_pixels\": "
               << transient_pool.policy.max_texture_reuse_waste_pixels
               << ",\n";
        output << "    \"max_buffer_reuse_waste_bytes\": "
               << transient_pool.policy.max_buffer_reuse_waste_bytes
               << ",\n";
        output << "    \"free_texture_count\": "
               << transient_pool.free_texture_count << ",\n";
        output << "    \"free_texture_bytes\": "
               << transient_pool.free_texture_bytes << ",\n";
        output << "    \"free_buffer_count\": "
               << transient_pool.free_buffer_count << ",\n";
        output << "    \"free_buffer_bytes\": "
               << transient_pool.free_buffer_bytes << ",\n";
        output << "    \"in_flight_texture_count\": "
               << transient_pool.in_flight_texture_count << ",\n";
        output << "    \"in_flight_texture_bytes\": "
               << transient_pool.in_flight_texture_bytes << ",\n";
        output << "    \"in_flight_buffer_count\": "
               << transient_pool.in_flight_buffer_count << ",\n";
        output << "    \"in_flight_buffer_bytes\": "
               << transient_pool.in_flight_buffer_bytes << ",\n";
        output << "    \"release_serial\": "
               << transient_pool.release_serial << ",\n";
        output << "    \"texture_allocations\": "
               << transient_pool.texture_allocations << ",\n";
        output << "    \"texture_reuses\": "
               << transient_pool.texture_reuses << ",\n";
        output << "    \"texture_oversized_reuses\": "
               << transient_pool.texture_oversized_reuses << ",\n";
        output << "    \"texture_sampled_oversized_reuse_rejections\": "
               << transient_pool
                      .texture_sampled_oversized_reuse_rejections
               << ",\n";
        output << "    \"texture_evictions\": "
               << transient_pool.texture_evictions << ",\n";
        output << "    \"buffer_allocations\": "
               << transient_pool.buffer_allocations << ",\n";
        output << "    \"buffer_reuses\": "
               << transient_pool.buffer_reuses << ",\n";
        output << "    \"buffer_oversized_reuses\": "
               << transient_pool.buffer_oversized_reuses << ",\n";
        output << "    \"buffer_evictions\": "
               << transient_pool.buffer_evictions << "\n";
        output << "  },\n";
        const RenderThreadingStats render_threading =
            engine.GetRenderer() ?
                engine.GetRenderer()->GetRenderThreadingStats() :
                RenderThreadingStats{};
        output << "  \"render_threading\": {\n";
        output << "    \"requested_enabled\": "
               << (render_threading.requested_enabled ? "true" : "false")
               << ",\n";
        output << "    \"active\": "
               << (render_threading.active ? "true" : "false") << ",\n";
        output << "    \"fallback\": "
               << (render_threading.fallback ? "true" : "false") << ",\n";
        output << "    \"fallback_reason\": \""
               << detail::JsonEscape(render_threading.fallback_reason)
               << "\",\n";
        output << "    \"worker_count\": "
               << render_threading.worker_count << ",\n";
        output << "    \"job_count\": "
               << render_threading.job_count << ",\n";
        output << "    \"visibility_job_count\": "
               << render_threading.visibility_job_count << ",\n";
        output << "    \"command_recording_job_count\": "
               << render_threading.command_recording_job_count << ",\n";
        output << "    \"source_draw_count\": "
               << render_threading.source_draw_count << ",\n";
        output << "    \"visible_draw_count\": "
               << render_threading.visible_draw_count << ",\n";
        output << "    \"submitted_draw_count\": "
               << render_threading.submitted_draw_count << ",\n";
        output << "    \"instanced_batch_count\": "
               << render_threading.instanced_batch_count << ",\n";
        output << "    \"instanced_instance_count\": "
               << render_threading.instanced_instance_count << ",\n";
        output << "    \"draw_reduction_count\": "
               << render_threading.draw_reduction_count << ",\n";
        output << "    \"queue_high_watermark\": "
               << render_threading.queue_high_watermark << ",\n";
        output << "    \"prepared_draw_count\": "
               << render_threading.prepared_draw_count << ",\n";
        output << "    \"secondary_command_buffer_count\": "
               << render_threading.secondary_command_buffer_count << ",\n";
        output << "    \"prepare_cpu_time_ms\": "
               << render_threading.prepare_cpu_time_ms << ",\n";
        output << "    \"worker_wait_time_ms\": "
               << render_threading.worker_wait_time_ms << ",\n";
        output << "    \"auto_instancing_cpu_time_ms\": "
               << render_threading.auto_instancing_cpu_time_ms << ",\n";
        output << "    \"command_prepare_cpu_time_ms\": "
               << render_threading.command_prepare_cpu_time_ms << ",\n";
        output << "    \"command_record_cpu_time_ms\": "
               << render_threading.command_record_cpu_time_ms << ",\n";
        output << "    \"command_record_wait_time_ms\": "
               << render_threading.command_record_wait_time_ms << "\n";
        output << "  }\n";
        output << "}\n";

        if (!output) {
            if (error_message) {
                *error_message =
                    "Failed to write perf report: " + report_path.string();
            }
            return false;
        }
        return true;
    }

    void Update(Engine& engine) {
        ++frame_count_;

        const bool reached_target_frame =
            frame_count_ >= options_.target_frame;
        if (!screenshot_requested_ && reached_target_frame &&
            !options_.screenshot_path.empty()) {
            engine.RequestScreenshot(options_.screenshot_path);
            screenshot_requested_ = true;
            if (options_.exit_after_screenshot) {
                engine.RequestShutdown();
            }
        }
    }

private:
    ExampleRuntimeOptions options_;
    uint64_t frame_count_ = 0;
    bool screenshot_requested_ = false;
};

}  // namespace leisure::examples
