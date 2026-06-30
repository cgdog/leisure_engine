#pragma once

#include <cstdint>
#include <string>

namespace leisure {

struct PerformanceStatsConfig {
    float smoothing_factor = 0.1f;
    bool show_overlay = true;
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
};

enum class PerformanceDrawCategory {
    Scene,
    UI,
    Other,
};

class PerformanceStats {
public:
    explicit PerformanceStats(const PerformanceStatsConfig& config = {});

    void BeginFrame(float delta_time);
    void EndFrame(float cpu_frame_time_ms);
    void RecordDrawCall(
        uint64_t triangle_count,
        PerformanceDrawCategory category = PerformanceDrawCategory::Scene);
    void RecordDrawCalls(
        uint64_t draw_call_count, uint64_t triangle_count,
        PerformanceDrawCategory category);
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
    bool has_timing_sample_ = false;
};

}  // namespace leisure
