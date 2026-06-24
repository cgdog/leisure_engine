#pragma once

namespace leisure {

class GameUI;
struct PerformanceSnapshot;

void DrawPerformanceStatsUI(
    GameUI& ui, const PerformanceSnapshot& snapshot);

}  // namespace leisure
