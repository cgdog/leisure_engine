#pragma once

#include "leisure/core/memory.h"
#include "leisure/rhi/rhi_device.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace leisure {

/** Sampling and overlay settings for PerformanceStats. */
struct PerformanceStatsConfig {
    /** Exponential smoothing weight applied to each new frame sample. */
    float smoothing_factor = 0.1f;
    /** Initial visibility of the built-in statistics overlay. */
    bool show_overlay = true;
    /** Records per-pass GPU timestamps when the active RHI supports them. */
    bool enable_gpu_timestamps = false;
    /** Samples process and graphics-memory telemetry when enabled. */
    bool enable_memory_snapshots = false;
    /** Minimum time between comparatively expensive memory samples. */
    float memory_snapshot_interval_seconds = 1.0f;
};

/** CPU timing recorded for one RenderGraph pass. */
struct PerformancePassTiming {
    /** Human-readable graph pass name. */
    std::string pass_name;
    /** Stable profiler grouping label. */
    std::string profiling_label;
    /** Execution order after dependency scheduling. */
    uint32_t pass_order = 0;
    /** Original graph insertion index. */
    uint32_t pass_index = 0;
    /** CPU duration in milliseconds. */
    double cpu_time_ms = 0.0;
    /** Draw calls and triangles submitted while this pass executed. */
    uint64_t draw_calls = 0;
    uint64_t triangles = 0;
};

/** GPU timestamp duration recorded for one RenderGraph pass. */
struct PerformanceGpuPassTiming {
    /** Human-readable graph pass name. */
    std::string pass_name;
    /** Stable profiler grouping label. */
    std::string profiling_label;
    /** Execution order after dependency scheduling. */
    uint32_t pass_order = 0;
    /** Original graph insertion index. */
    uint32_t pass_index = 0;
    /** GPU duration in milliseconds. */
    double gpu_time_ms = 0.0;
};

/** Hierarchical application or engine CPU timing scope. */
struct PerformanceCpuScopeTiming {
    /** Human-readable scope name. */
    std::string scope_name;
    /** Optional grouping category. */
    std::string category;
    /** Nesting depth used by timeline tooling. */
    uint32_t depth = 0;
    /** CPU duration in milliseconds. */
    double cpu_time_ms = 0.0;
};

/** Immutable aggregate published after a completed frame. */
struct PerformanceSnapshot {
    /** Name of the active graphics backend. */
    std::string rhi_backend_name;
    /** Smoothed frames per second. */
    float fps = 0.0f;
    /** Smoothed wall-clock frame time in milliseconds. */
    float frame_time_ms = 0.0f;
    /** Unsmoothed wall-clock delta supplied for the latest frame. */
    float raw_frame_time_ms = 0.0f;
    /** CPU work duration for the latest frame. */
    float cpu_frame_time_ms = 0.0f;
    /** Total executed draw calls. */
    uint64_t draw_calls = 0;
    /** Total submitted triangles. */
    uint64_t triangles = 0;
    /** Scene-category draw calls and triangles. */
    uint64_t scene_draw_calls = 0;
    uint64_t scene_triangles = 0;
    /** UI-category draw calls and triangles. */
    uint64_t ui_draw_calls = 0;
    uint64_t ui_triangles = 0;
    /** Unclassified draw calls and triangles. */
    uint64_t other_draw_calls = 0;
    uint64_t other_triangles = 0;
    /** CPU process/tracked allocation memory captured at frame end. */
    CPUMemorySnapshot cpu_memory;
    /** Backend allocator and device residency memory captured at frame end. */
    RHIMemorySnapshot gpu_memory;
    /** Per-pass CPU timings for the frame. */
    std::vector<PerformancePassTiming> render_graph_pass_timings;
    /** Per-pass GPU timings for the frame. */
    std::vector<PerformanceGpuPassTiming> render_graph_gpu_pass_timings;
    /** Application and engine CPU scopes for the frame. */
    std::vector<PerformanceCpuScopeTiming> cpu_scope_timings;
};

/** Logical category used to split draw and triangle totals. */
enum class PerformanceDrawCategory {
    Scene,
    UI,
    Other,
};

/** Collects smoothed frame, draw, CPU, and GPU measurements. */
class PerformanceStats {
public:
    /** Move-only RAII timer that records a CPU scope on destruction. */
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

        /** Stops this timer without recording a sample. */
        void Cancel();

    private:
        PerformanceStats* stats_ = nullptr;
        std::string scope_name_;
        std::string category_;
        uint32_t depth_ = 0;
        std::chrono::high_resolution_clock::time_point start_time_;
    };

    /** Creates a collector using the requested smoothing configuration. */
    explicit PerformanceStats(const PerformanceStatsConfig& config = {});

    /** Resets per-frame counters and incorporates the latest delta time. */
    void BeginFrame(float delta_time);
    /** Publishes a snapshot with the completed CPU frame duration. */
    void EndFrame(float cpu_frame_time_ms);
    /** Records one executed draw and its triangle count. */
    void RecordDrawCall(
        uint64_t triangle_count,
        PerformanceDrawCategory category = PerformanceDrawCategory::Scene);
    /** Records a batch of executed draws and triangles. */
    void RecordDrawCalls(
        uint64_t draw_call_count, uint64_t triangle_count,
        PerformanceDrawCategory category);
    /** Records CPU timing for a RenderGraph pass. */
    void RecordRenderGraphPass(
        std::string pass_name, std::string profiling_label,
        uint32_t pass_order, uint32_t pass_index, double cpu_time_ms);
    /** Records GPU timestamp duration for a RenderGraph pass. */
    void RecordRenderGraphGpuPass(
        std::string pass_name, std::string profiling_label,
        uint32_t pass_order, uint32_t pass_index, double gpu_time_ms);
    /** Records an already-measured hierarchical CPU scope. */
    void RecordCpuScope(
        std::string scope_name, std::string category,
        uint32_t depth, double cpu_time_ms);
    /** Starts an RAII CPU timing scope. */
    ScopedCpuTimer MeasureCpuScope(
        std::string scope_name, std::string category = {},
        uint32_t depth = 0);
    /** Sets the backend name published in subsequent snapshots. */
    void SetRHIBackendName(std::string name);
    /** Publishes CPU and GPU memory telemetry with the next frame snapshot. */
    void SetMemorySnapshots(CPUMemorySnapshot cpu, RHIMemorySnapshot gpu);

    /** Returns the most recently completed frame snapshot. */
    const PerformanceSnapshot& GetSnapshot() const { return snapshot_; }
    /** Current-frame totals used to attribute work to sequential graph passes. */
    uint64_t GetCurrentDrawCallCount() const { return current_draw_calls_; }
    uint64_t GetCurrentTriangleCount() const { return current_triangles_; }

    /** Returns whether the built-in overlay should be drawn. */
    bool IsOverlayVisible() const { return config_.show_overlay; }
    /** Controls built-in overlay visibility. */
    void SetOverlayVisible(bool visible) { config_.show_overlay = visible; }
    /** Returns whether the renderer should emit per-pass GPU timestamps. */
    bool AreGpuTimestampsEnabled() const {
        return config_.enable_gpu_timestamps;
    }

private:
    PerformanceStatsConfig config_;
    PerformanceSnapshot snapshot_;
    float current_frame_time_ms_ = 0.0f;
    float current_raw_frame_time_ms_ = 0.0f;
    float current_fps_ = 0.0f;
    uint64_t current_draw_calls_ = 0;
    uint64_t current_triangles_ = 0;
    uint64_t current_scene_draw_calls_ = 0;
    uint64_t current_scene_triangles_ = 0;
    uint64_t current_ui_draw_calls_ = 0;
    uint64_t current_ui_triangles_ = 0;
    uint64_t current_other_draw_calls_ = 0;
    uint64_t current_other_triangles_ = 0;
    uint64_t current_render_graph_attributed_draw_calls_ = 0;
    uint64_t current_render_graph_attributed_triangles_ = 0;
    std::vector<PerformancePassTiming> current_render_graph_pass_timings_;
    std::vector<PerformanceGpuPassTiming>
        current_render_graph_gpu_pass_timings_;
    std::vector<PerformanceCpuScopeTiming> current_cpu_scope_timings_;
    CPUMemorySnapshot current_cpu_memory_;
    RHIMemorySnapshot current_gpu_memory_;
    bool has_timing_sample_ = false;
};

}  // namespace leisure
