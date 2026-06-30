#include "leisure/ui/performance_stats_ui.h"

#include "leisure/core/localization.h"
#include "leisure/core/performance_stats.h"
#include "leisure/ui/tool_ui.h"

#include <algorithm>
#include <string>
#include <string_view>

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
    };

    localization->AddTranslations("en", kEnglish);
    localization->AddTranslations("zh-Hans", kChinese);
}

void DrawPerformanceStatsUI(
    ToolUI& ui, const PerformanceSnapshot& snapshot,
    const Localization* localization) {
    constexpr float kWindowWidth = 250.0f;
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
    }
    ui.EndWindow();
}

}  // namespace leisure
