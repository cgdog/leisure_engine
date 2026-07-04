#include <leisure/core/performance_stats.h>

#include <utility>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(PerformanceStatsTest, CpuScopesAreCapturedInSnapshot) {
    PerformanceStats stats;

    stats.BeginFrame(1.0f / 60.0f);
    stats.RecordCpuScope("FrameScheduler", "engine", 0, 1.25);
    stats.RecordCpuScope("Physics", "simulation", 1, -2.0);
    stats.EndFrame(3.0f);

    const PerformanceSnapshot& snapshot = stats.GetSnapshot();
    ASSERT_EQ(snapshot.cpu_scope_timings.size(), 2u);
    EXPECT_EQ(snapshot.cpu_scope_timings[0].scope_name, "FrameScheduler");
    EXPECT_EQ(snapshot.cpu_scope_timings[0].category, "engine");
    EXPECT_EQ(snapshot.cpu_scope_timings[0].depth, 0u);
    EXPECT_DOUBLE_EQ(snapshot.cpu_scope_timings[0].cpu_time_ms, 1.25);
    EXPECT_EQ(snapshot.cpu_scope_timings[1].scope_name, "Physics");
    EXPECT_EQ(snapshot.cpu_scope_timings[1].category, "simulation");
    EXPECT_EQ(snapshot.cpu_scope_timings[1].depth, 1u);
    EXPECT_DOUBLE_EQ(snapshot.cpu_scope_timings[1].cpu_time_ms, 0.0);
}

TEST(PerformanceStatsTest, BeginFrameClearsCpuScopeSamples) {
    PerformanceStats stats;

    stats.BeginFrame(1.0f / 60.0f);
    stats.RecordCpuScope("First", "test", 0, 0.5);
    stats.EndFrame(0.5f);
    ASSERT_EQ(stats.GetSnapshot().cpu_scope_timings.size(), 1u);

    stats.BeginFrame(1.0f / 60.0f);
    stats.EndFrame(0.25f);

    EXPECT_TRUE(stats.GetSnapshot().cpu_scope_timings.empty());
}

TEST(PerformanceStatsTest, ScopedCpuTimerRecordsOnDestruction) {
    PerformanceStats stats;

    stats.BeginFrame(1.0f / 60.0f);
    {
        auto timer = stats.MeasureCpuScope("Scoped", "test", 2);
    }
    stats.EndFrame(0.5f);

    const PerformanceSnapshot& snapshot = stats.GetSnapshot();
    ASSERT_EQ(snapshot.cpu_scope_timings.size(), 1u);
    EXPECT_EQ(snapshot.cpu_scope_timings[0].scope_name, "Scoped");
    EXPECT_EQ(snapshot.cpu_scope_timings[0].category, "test");
    EXPECT_EQ(snapshot.cpu_scope_timings[0].depth, 2u);
    EXPECT_GE(snapshot.cpu_scope_timings[0].cpu_time_ms, 0.0);
}

TEST(PerformanceStatsTest, MovedScopedCpuTimerRecordsOnce) {
    PerformanceStats stats;

    stats.BeginFrame(1.0f / 60.0f);
    {
        auto first = stats.MeasureCpuScope("Moved", "test", 0);
        auto second = std::move(first);
        (void)second;
    }
    stats.EndFrame(0.5f);

    ASSERT_EQ(stats.GetSnapshot().cpu_scope_timings.size(), 1u);
    EXPECT_EQ(stats.GetSnapshot().cpu_scope_timings[0].scope_name, "Moved");
}

TEST(PerformanceStatsTest, ScopedCpuTimerCanBeCanceled) {
    PerformanceStats stats;

    stats.BeginFrame(1.0f / 60.0f);
    {
        auto timer = stats.MeasureCpuScope("Canceled", "test", 0);
        timer.Cancel();
    }
    stats.EndFrame(0.5f);

    EXPECT_TRUE(stats.GetSnapshot().cpu_scope_timings.empty());
}

}  // namespace
}  // namespace leisure
