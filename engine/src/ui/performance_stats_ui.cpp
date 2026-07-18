#include "leisure/ui/performance_stats_ui.h"

#include "leisure/core/localization.h"
#include "leisure/core/performance_stats.h"
#include "leisure/ui/tool_ui.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {
namespace {

std::string T(
    const Localization* localization, std::string_view key,
    std::string_view fallback) {
    if (!localization) {
        return std::string(fallback);
    }
    const std::string_view translated = localization->Translate(key);
    return translated == key ? std::string(fallback) : std::string(translated);
}

struct TimingSummary {
    std::size_t count = 0;
    double total_time_ms = 0.0;
    double max_time_ms = 0.0;
};

TimingSummary SummarizeCpuPassTimings(
    const std::vector<PerformancePassTiming>& timings) {
    TimingSummary summary;
    summary.count = timings.size();
    for (const PerformancePassTiming& timing : timings) {
        summary.total_time_ms += timing.cpu_time_ms;
        summary.max_time_ms =
            std::max(summary.max_time_ms, timing.cpu_time_ms);
    }
    return summary;
}

TimingSummary SummarizeGpuPassTimings(
    const std::vector<PerformanceGpuPassTiming>& timings) {
    TimingSummary summary;
    summary.count = timings.size();
    for (const PerformanceGpuPassTiming& timing : timings) {
        summary.total_time_ms += timing.gpu_time_ms;
        summary.max_time_ms =
            std::max(summary.max_time_ms, timing.gpu_time_ms);
    }
    return summary;
}

TimingSummary SummarizeCpuScopes(
    const std::vector<PerformanceCpuScopeTiming>& timings) {
    TimingSummary summary;
    summary.count = timings.size();
    for (const PerformanceCpuScopeTiming& timing : timings) {
        summary.total_time_ms += timing.cpu_time_ms;
        summary.max_time_ms =
            std::max(summary.max_time_ms, timing.cpu_time_ms);
    }
    return summary;
}

}  // namespace

void RegisterPerformanceStatsUILocalization(Localization* localization) {
    if (!localization) return;
    using LT = LocalizedText;

    constexpr LT kEnglish[] = {
        {"engine.perf.title", "Performance"},
        {"engine.perf.rhi_backend", "RHI backend"},
        {"engine.perf.fps", "FPS"},
        {"engine.perf.frame_time", "Frame time"},
        {"engine.perf.cpu_frame", "CPU frame"},
        {"engine.perf.draw_calls", "Draw calls"},
        {"engine.perf.triangles", "Triangles"},
        {"engine.perf.scene_draws", "Scene draws"},
        {"engine.perf.scene_tris", "Scene tris"},
        {"engine.perf.ui_draws", "UI draws"},
        {"engine.perf.ui_tris", "UI tris"},
        {"engine.perf.other_draws", "Other draws"},
        {"engine.perf.other_tris", "Other tris"},
        {"engine.perf.render_graph_cpu", "RenderGraph CPU"},
        {"engine.perf.render_graph_gpu", "RenderGraph GPU"},
        {"engine.perf.cpu_scopes", "CPU scopes"},
        {"engine.perf.cpu_memory", "CPU memory"},
        {"engine.perf.gpu_memory", "GPU memory"},
        {"engine.perf.resident", "resident"},
        {"engine.perf.private", "private"},
        {"engine.perf.tracked", "tracked"},
        {"engine.perf.allocator", "allocator"},
        {"engine.perf.timings_unavailable", "unavailable"},
    };

    constexpr LT kChinese[] = {
        {"engine.perf.title", "性能"},
        {"engine.perf.rhi_backend", "RHI后端"},
        {"engine.perf.fps", "FPS"},
        {"engine.perf.frame_time", "帧时间"},
        {"engine.perf.cpu_frame", "CPU帧"},
        {"engine.perf.draw_calls", "绘制调用"},
        {"engine.perf.triangles", "三角形"},
        {"engine.perf.scene_draws", "场景绘制"},
        {"engine.perf.scene_tris", "场景三角形"},
        {"engine.perf.ui_draws", "UI绘制"},
        {"engine.perf.ui_tris", "UI三角形"},
        {"engine.perf.other_draws", "其他绘制"},
        {"engine.perf.other_tris", "其他三角形"},
        {"engine.perf.render_graph_cpu", "RenderGraph CPU"},
        {"engine.perf.render_graph_gpu", "RenderGraph GPU"},
        {"engine.perf.cpu_scopes", "CPU scope"},
        {"engine.perf.cpu_memory", "CPU memory"},
        {"engine.perf.gpu_memory", "GPU memory"},
        {"engine.perf.resident", "resident"},
        {"engine.perf.private", "private"},
        {"engine.perf.tracked", "tracked"},
        {"engine.perf.allocator", "allocator"},
        {"engine.perf.timings_unavailable", "不可用"},
    };

    localization->AddTranslations("en", kEnglish);
    localization->AddTranslations("zh-Hans", kChinese);
}

void DrawPerformanceStatsUI(
    ToolUI& ui, const PerformanceSnapshot& snapshot,
    const Localization* localization) {
    constexpr float kWindowWidth = 300.0f;
    constexpr float kMargin = 10.0f;
    ui.SetNextWindowPosition(
        std::max(kMargin, ui.GetDisplayWidth() - kWindowWidth - kMargin),
        kMargin, ToolUICondition::Always);
    ui.SetNextWindowSize(kWindowWidth, 0.0f);
    if (ui.BeginWindow(T(localization, "engine.perf.title", "Performance"))) {
        const std::string fps = T(localization, "engine.perf.fps", "FPS");
        const std::string rhi_backend =
            T(localization, "engine.perf.rhi_backend", "RHI backend");
        const std::string frame_time =
            T(localization, "engine.perf.frame_time", "Frame time");
        const std::string cpu_frame =
            T(localization, "engine.perf.cpu_frame", "CPU frame");
        const std::string draw_calls =
            T(localization, "engine.perf.draw_calls", "Draw calls");
        const std::string triangles =
            T(localization, "engine.perf.triangles", "Triangles");
        const std::string scene_draws =
            T(localization, "engine.perf.scene_draws", "Scene draws");
        const std::string scene_tris =
            T(localization, "engine.perf.scene_tris", "Scene tris");
        const std::string ui_draws =
            T(localization, "engine.perf.ui_draws", "UI draws");
        const std::string ui_tris =
            T(localization, "engine.perf.ui_tris", "UI tris");
        const std::string other_draws =
            T(localization, "engine.perf.other_draws", "Other draws");
        const std::string other_tris =
            T(localization, "engine.perf.other_tris", "Other tris");
        const std::string render_graph_cpu =
            T(localization, "engine.perf.render_graph_cpu",
              "RenderGraph CPU");
        const std::string render_graph_gpu =
            T(localization, "engine.perf.render_graph_gpu",
              "RenderGraph GPU");
        const std::string cpu_scopes =
            T(localization, "engine.perf.cpu_scopes", "CPU scopes");
        const std::string cpu_memory =
            T(localization, "engine.perf.cpu_memory", "CPU memory");
        const std::string gpu_memory =
            T(localization, "engine.perf.gpu_memory", "GPU memory");
        const std::string resident =
            T(localization, "engine.perf.resident", "resident");
        const std::string private_memory =
            T(localization, "engine.perf.private", "private");
        const std::string tracked =
            T(localization, "engine.perf.tracked", "tracked");
        const std::string allocator =
            T(localization, "engine.perf.allocator", "allocator");
        const std::string timings_unavailable =
            T(localization, "engine.perf.timings_unavailable",
              "unavailable");

        const TimingSummary render_graph_cpu_summary =
            SummarizeCpuPassTimings(snapshot.render_graph_pass_timings);
        const TimingSummary render_graph_gpu_summary =
            SummarizeGpuPassTimings(snapshot.render_graph_gpu_pass_timings);
        const TimingSummary cpu_scope_summary =
            SummarizeCpuScopes(snapshot.cpu_scope_timings);

        if (!snapshot.rhi_backend_name.empty()) {
            ui.TextFormat(
                "%s: %s", rhi_backend.c_str(),
                snapshot.rhi_backend_name.c_str());
        }
        ui.TextFormat("%s: %.1f", fps.c_str(), snapshot.fps);
        ui.TextFormat(
            "%s: %.2f ms", frame_time.c_str(), snapshot.frame_time_ms);
        ui.TextFormat(
            "%s: %.2f ms", cpu_frame.c_str(), snapshot.cpu_frame_time_ms);
        constexpr double kBytesPerMiB = 1024.0 * 1024.0;
        ui.Separator();
        if (snapshot.cpu_memory.process_metrics_available) {
            ui.TextFormat(
                "%s: %.1f MiB %s, %.1f MiB %s", cpu_memory.c_str(),
                snapshot.cpu_memory.process_resident_bytes / kBytesPerMiB,
                resident.c_str(),
                snapshot.cpu_memory.process_private_bytes / kBytesPerMiB,
                private_memory.c_str());
        } else {
            ui.TextFormat("%s: %s", cpu_memory.c_str(),
                          timings_unavailable.c_str());
        }
        ui.TextFormat(
            "  %s: %.2f MiB live / %.2f MiB peak, %llu allocs",
            tracked.c_str(),
            snapshot.cpu_memory.tracked_live_bytes / kBytesPerMiB,
            snapshot.cpu_memory.tracked_peak_bytes / kBytesPerMiB,
            static_cast<unsigned long long>(
                snapshot.cpu_memory.tracked_live_allocations));
        if (snapshot.gpu_memory.available) {
            const double budget_percent =
                snapshot.gpu_memory.budget_bytes > 0
                    ? 100.0 * snapshot.gpu_memory.usage_bytes /
                          snapshot.gpu_memory.budget_bytes
                    : 0.0;
            ui.TextFormat(
                "%s: %.1f / %.1f MiB (%.1f%%)", gpu_memory.c_str(),
                snapshot.gpu_memory.usage_bytes / kBytesPerMiB,
                snapshot.gpu_memory.budget_bytes / kBytesPerMiB,
                budget_percent);
            if (snapshot.gpu_memory.allocator_details_available) {
                ui.TextFormat(
                    "  %s: %.1f / %.1f MiB, %llu allocations",
                    allocator.c_str(),
                    snapshot.gpu_memory.allocator_allocation_bytes /
                        kBytesPerMiB,
                    snapshot.gpu_memory.allocator_block_bytes / kBytesPerMiB,
                    static_cast<unsigned long long>(
                        snapshot.gpu_memory.allocation_count));
            }
        } else {
            ui.TextFormat("%s: %s", gpu_memory.c_str(),
                          timings_unavailable.c_str());
        }
        ui.Separator();
        ui.TextFormat(
            "%s: %llu", draw_calls.c_str(),
            static_cast<unsigned long long>(snapshot.draw_calls));
        ui.TextFormat(
            "%s: %llu", triangles.c_str(),
            static_cast<unsigned long long>(snapshot.triangles));
        ui.Separator();
        ui.TextFormat(
            "%s: %llu", scene_draws.c_str(),
            static_cast<unsigned long long>(snapshot.scene_draw_calls));
        ui.TextFormat(
            "%s: %llu", scene_tris.c_str(),
            static_cast<unsigned long long>(snapshot.scene_triangles));
        ui.TextFormat(
            "%s: %llu", ui_draws.c_str(),
            static_cast<unsigned long long>(snapshot.ui_draw_calls));
        ui.TextFormat(
            "%s: %llu", ui_tris.c_str(),
            static_cast<unsigned long long>(snapshot.ui_triangles));
        ui.TextFormat(
            "%s: %llu", other_draws.c_str(),
            static_cast<unsigned long long>(snapshot.other_draw_calls));
        ui.TextFormat(
            "%s: %llu", other_tris.c_str(),
            static_cast<unsigned long long>(snapshot.other_triangles));
        ui.Separator();
        ui.TextFormat(
            "%s: %zu passes",
            render_graph_cpu.c_str(), render_graph_cpu_summary.count);
        ui.TextFormat(
            "  %.2f ms total, %.2f ms max",
            render_graph_cpu_summary.total_time_ms,
            render_graph_cpu_summary.max_time_ms);
        if (render_graph_gpu_summary.count > 0) {
            ui.TextFormat(
                "%s: %zu passes",
                render_graph_gpu.c_str(), render_graph_gpu_summary.count);
            ui.TextFormat(
                "  %.2f ms total, %.2f ms max",
                render_graph_gpu_summary.total_time_ms,
                render_graph_gpu_summary.max_time_ms);
        } else {
            ui.TextFormat(
                "%s: %s", render_graph_gpu.c_str(),
                timings_unavailable.c_str());
        }
        ui.TextFormat(
            "%s: %zu scopes",
            cpu_scopes.c_str(), cpu_scope_summary.count);
        ui.TextFormat(
            "  %.2f ms total, %.2f ms max",
            cpu_scope_summary.total_time_ms,
            cpu_scope_summary.max_time_ms);
    }
    ui.EndWindow();
}

}  // namespace leisure
