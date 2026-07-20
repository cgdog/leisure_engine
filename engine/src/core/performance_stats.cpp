#include "leisure/core/performance_stats.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace leisure {

PerformanceStats::ScopedCpuTimer::ScopedCpuTimer(
    PerformanceStats* stats, std::string scope_name, std::string category,
    uint32_t depth)
    : stats_(stats),
      scope_name_(std::move(scope_name)),
      category_(std::move(category)),
      depth_(depth),
      start_time_(std::chrono::high_resolution_clock::now()) {
}

PerformanceStats::ScopedCpuTimer::ScopedCpuTimer(
    ScopedCpuTimer&& other) noexcept
    : stats_(other.stats_),
      scope_name_(std::move(other.scope_name_)),
      category_(std::move(other.category_)),
      depth_(other.depth_),
      start_time_(other.start_time_) {
    other.stats_ = nullptr;
}

PerformanceStats::ScopedCpuTimer& PerformanceStats::ScopedCpuTimer::operator=(
    ScopedCpuTimer&& other) noexcept {
    if (this != &other) {
        Cancel();
        stats_ = other.stats_;
        scope_name_ = std::move(other.scope_name_);
        category_ = std::move(other.category_);
        depth_ = other.depth_;
        start_time_ = other.start_time_;
        other.stats_ = nullptr;
    }
    return *this;
}

PerformanceStats::ScopedCpuTimer::~ScopedCpuTimer() {
    if (!stats_) {
        return;
    }
    const auto end_time = std::chrono::high_resolution_clock::now();
    const double cpu_time_ms =
        std::chrono::duration<double, std::milli>(
            end_time - start_time_).count();
    stats_->RecordCpuScope(
        std::move(scope_name_), std::move(category_), depth_, cpu_time_ms);
}

void PerformanceStats::ScopedCpuTimer::Cancel() {
    stats_ = nullptr;
}

PerformanceStats::PerformanceStats(const PerformanceStatsConfig& config)
    : config_(config) {
    config_.smoothing_factor =
        std::clamp(config_.smoothing_factor, 0.0f, 1.0f);
}

void PerformanceStats::BeginFrame(float delta_time) {
    current_draw_calls_ = 0;
    current_triangles_ = 0;
    current_scene_draw_calls_ = 0;
    current_scene_triangles_ = 0;
    current_ui_draw_calls_ = 0;
    current_ui_triangles_ = 0;
    current_other_draw_calls_ = 0;
    current_other_triangles_ = 0;
    current_render_graph_attributed_draw_calls_ = 0;
    current_render_graph_attributed_triangles_ = 0;
    current_render_graph_pass_timings_.clear();
    current_render_graph_gpu_pass_timings_.clear();
    current_cpu_scope_timings_.clear();

    current_raw_frame_time_ms_ = std::max(delta_time, 0.0f) * 1000.0f;
    if (delta_time <= 0.0f) {
        return;
    }

    const float frame_time_ms = delta_time * 1000.0f;
    if (!has_timing_sample_) {
        current_frame_time_ms_ = frame_time_ms;
        current_fps_ = 1000.0f / current_frame_time_ms_;
        has_timing_sample_ = true;
        return;
    }

    const float blend = config_.smoothing_factor;
    current_frame_time_ms_ +=
        (frame_time_ms - current_frame_time_ms_) * blend;
    current_fps_ = 1000.0f / std::max(current_frame_time_ms_, 0.0001f);
}

void PerformanceStats::EndFrame(float cpu_frame_time_ms) {
    snapshot_.fps = current_fps_;
    snapshot_.frame_time_ms = current_frame_time_ms_;
    snapshot_.raw_frame_time_ms = current_raw_frame_time_ms_;
    snapshot_.cpu_frame_time_ms = std::max(cpu_frame_time_ms, 0.0f);
    snapshot_.draw_calls = current_draw_calls_;
    snapshot_.triangles = current_triangles_;
    snapshot_.scene_draw_calls = current_scene_draw_calls_;
    snapshot_.scene_triangles = current_scene_triangles_;
    snapshot_.ui_draw_calls = current_ui_draw_calls_;
    snapshot_.ui_triangles = current_ui_triangles_;
    snapshot_.other_draw_calls = current_other_draw_calls_;
    snapshot_.other_triangles = current_other_triangles_;
    snapshot_.cpu_memory = current_cpu_memory_;
    snapshot_.gpu_memory = current_gpu_memory_;
    snapshot_.render_graph_pass_timings =
        current_render_graph_pass_timings_;
    snapshot_.render_graph_gpu_pass_timings =
        current_render_graph_gpu_pass_timings_;
    snapshot_.cpu_scope_timings = current_cpu_scope_timings_;
}

void PerformanceStats::RecordDrawCall(
    uint64_t triangle_count, PerformanceDrawCategory category) {
    RecordDrawCalls(1, triangle_count, category);
}

void PerformanceStats::RecordDrawCalls(
    uint64_t draw_call_count, uint64_t triangle_count,
    PerformanceDrawCategory category) {
    if (draw_call_count == 0) {
        return;
    }
    current_draw_calls_ += draw_call_count;
    current_triangles_ += triangle_count;
    switch (category) {
        case PerformanceDrawCategory::Scene:
            current_scene_draw_calls_ += draw_call_count;
            current_scene_triangles_ += triangle_count;
            break;
        case PerformanceDrawCategory::UI:
            current_ui_draw_calls_ += draw_call_count;
            current_ui_triangles_ += triangle_count;
            break;
        case PerformanceDrawCategory::Other:
            current_other_draw_calls_ += draw_call_count;
            current_other_triangles_ += triangle_count;
            break;
    }
}

void PerformanceStats::RecordRenderGraphPass(
    std::string pass_name, std::string profiling_label,
    uint32_t pass_order, uint32_t pass_index, double cpu_time_ms) {
    const uint64_t draw_calls =
        current_draw_calls_ - current_render_graph_attributed_draw_calls_;
    const uint64_t triangles =
        current_triangles_ - current_render_graph_attributed_triangles_;
    current_render_graph_attributed_draw_calls_ = current_draw_calls_;
    current_render_graph_attributed_triangles_ = current_triangles_;
    current_render_graph_pass_timings_.push_back({
        .pass_name = std::move(pass_name),
        .profiling_label = std::move(profiling_label),
        .pass_order = pass_order,
        .pass_index = pass_index,
        .cpu_time_ms = std::max(cpu_time_ms, 0.0),
        .draw_calls = draw_calls,
        .triangles = triangles,
    });
}

void PerformanceStats::RecordRenderGraphGpuPass(
    std::string pass_name, std::string profiling_label,
    uint32_t pass_order, uint32_t pass_index, double gpu_time_ms) {
    current_render_graph_gpu_pass_timings_.push_back({
        .pass_name = std::move(pass_name),
        .profiling_label = std::move(profiling_label),
        .pass_order = pass_order,
        .pass_index = pass_index,
        .gpu_time_ms = std::max(gpu_time_ms, 0.0),
    });
}

void PerformanceStats::RecordCpuScope(
    std::string scope_name, std::string category,
    uint32_t depth, double cpu_time_ms) {
    current_cpu_scope_timings_.push_back({
        .scope_name = std::move(scope_name),
        .category = std::move(category),
        .depth = depth,
        .cpu_time_ms = std::max(cpu_time_ms, 0.0),
    });
}

PerformanceStats::ScopedCpuTimer PerformanceStats::MeasureCpuScope(
    std::string scope_name, std::string category, uint32_t depth) {
    return ScopedCpuTimer(
        this, std::move(scope_name), std::move(category), depth);
}

void PerformanceStats::SetRHIBackendName(std::string name) {
    snapshot_.rhi_backend_name = std::move(name);
}

void PerformanceStats::SetMemorySnapshots(CPUMemorySnapshot cpu,
                                          RHIMemorySnapshot gpu) {
    current_cpu_memory_ = std::move(cpu);
    current_gpu_memory_ = std::move(gpu);
}

}  // namespace leisure
