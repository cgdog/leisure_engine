#pragma once

namespace leisure {

class Localization;
class ToolUI;
struct PerformanceSnapshot;

/** Registers built-in performance overlay translation strings. */
void RegisterPerformanceStatsUILocalization(Localization* localization);
/** Draws a completed performance snapshot in ToolUI. */
void DrawPerformanceStatsUI(
    ToolUI& ui, const PerformanceSnapshot& snapshot,
    const Localization* localization = nullptr);

}  // namespace leisure
