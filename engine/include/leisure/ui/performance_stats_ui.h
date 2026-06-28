#pragma once

namespace leisure {

class Localization;
class ToolUI;
struct PerformanceSnapshot;

void RegisterPerformanceStatsUILocalization(Localization* localization);
void DrawPerformanceStatsUI(
    ToolUI& ui, const PerformanceSnapshot& snapshot,
    const Localization* localization = nullptr);

}  // namespace leisure
