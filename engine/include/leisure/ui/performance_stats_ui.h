#pragma once

namespace leisure {

class ToolUI;
struct PerformanceSnapshot;

void DrawPerformanceStatsUI(
    ToolUI& ui, const PerformanceSnapshot& snapshot);

}  // namespace leisure
