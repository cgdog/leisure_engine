#include "leisure/ui/performance_stats_ui.h"

#include "leisure/core/performance_stats.h"
#include "leisure/ui/tool_ui.h"

#include <algorithm>

namespace leisure {

void DrawPerformanceStatsUI(
    ToolUI& ui, const PerformanceSnapshot& snapshot) {
    constexpr float kWindowWidth = 250.0f;
    constexpr float kMargin = 10.0f;
    ui.SetNextWindowPosition(
        std::max(kMargin, ui.GetDisplayWidth() - kWindowWidth - kMargin),
        kMargin, ToolUICondition::Always);
    ui.SetNextWindowSize(kWindowWidth, 0.0f);
    if (ui.BeginWindow("Performance")) {
        ui.TextFormat("FPS: %.1f", snapshot.fps);
        ui.TextFormat("Frame time: %.2f ms", snapshot.frame_time_ms);
        ui.TextFormat("CPU frame: %.2f ms", snapshot.cpu_frame_time_ms);
        ui.Separator();
        ui.TextFormat(
            "Draw calls: %llu",
            static_cast<unsigned long long>(snapshot.draw_calls));
        ui.TextFormat(
            "Triangles: %llu",
            static_cast<unsigned long long>(snapshot.triangles));
        ui.Separator();
        ui.TextFormat(
            "Scene draws: %llu",
            static_cast<unsigned long long>(snapshot.scene_draw_calls));
        ui.TextFormat(
            "Scene tris: %llu",
            static_cast<unsigned long long>(snapshot.scene_triangles));
        ui.TextFormat(
            "UI draws: %llu",
            static_cast<unsigned long long>(snapshot.ui_draw_calls));
        ui.TextFormat(
            "UI tris: %llu",
            static_cast<unsigned long long>(snapshot.ui_triangles));
        ui.TextFormat(
            "Other draws: %llu",
            static_cast<unsigned long long>(snapshot.other_draw_calls));
        ui.TextFormat(
            "Other tris: %llu",
            static_cast<unsigned long long>(snapshot.other_triangles));
    }
    ui.EndWindow();
}

}  // namespace leisure
