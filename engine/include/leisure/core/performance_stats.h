#pragma once

#include <cstdint>

namespace leisure {

struct PerformanceStatsConfig {
    float smoothing_factor = 0.1f;
    bool show_overlay = true;
};

struct PerformanceSnapshot {
    float fps = 0.0f;
    float frame_time_ms = 0.0f;
    float cpu_frame_time_ms = 0.0f;
    uint64_t draw_calls = 0;
    uint64_t triangles = 0;
};

class PerformanceStats {
public:
    explicit PerformanceStats(const PerformanceStatsConfig& config = {});

    void BeginFrame(float delta_time);
    void EndFrame(float cpu_frame_time_ms);
    void RecordDrawCall(uint64_t triangle_count);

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
    bool has_timing_sample_ = false;
};

}  // namespace leisure
