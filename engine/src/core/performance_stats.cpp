#include "leisure/core/performance_stats.h"

#include <algorithm>

namespace leisure {

PerformanceStats::PerformanceStats(const PerformanceStatsConfig& config)
    : config_(config) {
    config_.smoothing_factor =
        std::clamp(config_.smoothing_factor, 0.0f, 1.0f);
}

void PerformanceStats::BeginFrame(float delta_time) {
    current_draw_calls_ = 0;
    current_triangles_ = 0;

    if (delta_time <= 0.0f) {
        return;
    }

    const float frame_time_ms = delta_time * 1000.0f;
    const float fps = 1.0f / delta_time;
    if (!has_timing_sample_) {
        current_frame_time_ms_ = frame_time_ms;
        current_fps_ = fps;
        has_timing_sample_ = true;
        return;
    }

    const float blend = config_.smoothing_factor;
    current_frame_time_ms_ +=
        (frame_time_ms - current_frame_time_ms_) * blend;
    current_fps_ += (fps - current_fps_) * blend;
}

void PerformanceStats::EndFrame(float cpu_frame_time_ms) {
    snapshot_.fps = current_fps_;
    snapshot_.frame_time_ms = current_frame_time_ms_;
    snapshot_.cpu_frame_time_ms = std::max(cpu_frame_time_ms, 0.0f);
    snapshot_.draw_calls = current_draw_calls_;
    snapshot_.triangles = current_triangles_;
}

void PerformanceStats::RecordDrawCall(uint64_t triangle_count) {
    ++current_draw_calls_;
    current_triangles_ += triangle_count;
}

}  // namespace leisure
