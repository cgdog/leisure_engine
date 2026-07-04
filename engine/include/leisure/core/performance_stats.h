#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace leisure {

struct PerformanceStatsConfig {
    float smoothing_factor = 0.1f;
    bool show_overlay = true;
};

struct PerformancePassTiming {
    std::string pass_name;
    std::string profiling_label;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    double cpu_time_ms = 0.0;
};

struct PerformanceGpuPassTiming {
    std::string pass_name;
    std::string profiling_label;
    uint32_t pass_order = 0;
    uint32_t pass_index = 0;
    double gpu_time_ms = 0.0;
};

struct PerformanceCpuScopeTiming {
    std::string scope_name;
    std::string category;
    uint32_t depth = 0;
    double cpu_time_ms = 0.0;
};

struct PerformanceSnapshot {
    std::string rhi_backend_name;
    float fps = 0.0f;
    float frame_time_ms = 0.0f;
    float cpu_frame_time_ms = 0.0f;
    uint64_t draw_calls = 0;
    uint64_t triangles = 0;
    uint64_t scene_draw_calls = 0;
    uint64_t scene_triangles = 0;
    uint64_t ui_draw_calls = 0;
    uint64_t ui_triangles = 0;
    uint64_t other_draw_calls = 0;
    uint64_t other_triangles = 0;
    std::vector<PerformancePassTiming> render_graph_pass_timings;
    std::vector<PerformanceGpuPassTiming> render_graph_gpu_pass_timings;
    std::vector<PerformanceCpuScopeTiming> cpu_scope_timings;
};

enum class PerformanceDrawCategory {
    Scene,
    UI,
    Other,
};

class PerformanceStats {
public:
    class ScopedCpuTimer {
    public:
        ScopedCpuTimer() = default;
        ScopedCpuTimer(PerformanceStats* stats, std::string scope_name,
                       std::string category, uint32_t depth);
        ScopedCpuTimer(const ScopedCpuTimer&) = delete;
        ScopedCpuTimer& operator=(const ScopedCpuTimer&) = delete;
        ScopedCpuTimer(ScopedCpuTimer&& other) noexcept;
        ScopedCpuTimer& operator=(ScopedCpuTimer&& other) noexcept;
        ~ScopedCpuTimer();

        void Cancel();

    private:
        PerformanceStats* stats_ = nullptr;
        std::string scope_name_;
        std::string category_;
        uint32_t depth_ = 0;
        std::chrono::high_resolution_clock::time_point start_time_;
    };

    explicit PerformanceStats(const PerformanceStatsConfig& config = {});

    void BeginFrame(float delta_time);
    void EndFrame(float cpu_frame_time_ms);
    void RecordDrawCall(
        uint64_t triangle_count,
        PerformanceDrawCategory category = PerformanceDrawCategory::Scene);
    void RecordDrawCalls(
        uint64_t draw_call_count, uint64_t triangle_count,
        PerformanceDrawCategory category);
    void RecordRenderGraphPass(
        std::string pass_name, std::string profiling_label,
        uint32_t pass_order, uint32_t pass_index, double cpu_time_ms);
    void RecordRenderGraphGpuPass(
        std::string pass_name, std::string profiling_label,
        uint32_t pass_order, uint32_t pass_index, double gpu_time_ms);
    void RecordCpuScope(
        std::string scope_name, std::string category,
        uint32_t depth, double cpu_time_ms);
    ScopedCpuTimer MeasureCpuScope(
        std::string scope_name, std::string category = {},
        uint32_t depth = 0);
    void SetRHIBackendName(std::string name);

    const PerformanceSnapshot& GetSnapshot() const { return snapshot_; }

    bool IsOverlayVisible() const { return config_.show_overlay; }
    void SetOverlayVisible(bool visible) { config_.show_overlay = visible; }

private:
    PerformanceStatsConfig config_;
    PerformanceSnapshot snapshot_;
    float current_frame_time_ms_ = 0.0f;
    float current_fps_ = 0.0f;
    uint64_t current_draw_calls_ = 0;
    uint64_t current_triangles_ = 0;
    uint64_t current_scene_draw_calls_ = 0;
    uint64_t current_scene_triangles_ = 0;
    uint64_t current_ui_draw_calls_ = 0;
    uint64_t current_ui_triangles_ = 0;
    uint64_t current_other_draw_calls_ = 0;
    uint64_t current_other_triangles_ = 0;
    std::vector<PerformancePassTiming> current_render_graph_pass_timings_;
    std::vector<PerformanceGpuPassTiming>
        current_render_graph_gpu_pass_timings_;
    std::vector<PerformanceCpuScopeTiming> current_cpu_scope_timings_;
    bool has_timing_sample_ = false;
};

}  // namespace leisure
