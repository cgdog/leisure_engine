#include <leisure/core/performance_stats.h>

#include <utility>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(PerformanceStatsTest, GpuTimestampsAreOptIn) {
    PerformanceStats default_stats;
    PerformanceStats enabled_stats({.enable_gpu_timestamps = true});

    EXPECT_FALSE(default_stats.AreGpuTimestampsEnabled());
    EXPECT_TRUE(enabled_stats.AreGpuTimestampsEnabled());
}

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

TEST(PerformanceStatsTest, FpsIsDerivedFromSmoothedFrameTime) {
    PerformanceStats stats({.smoothing_factor = 0.1f});

    stats.BeginFrame(0.001f);
    stats.EndFrame(0.5f);
    stats.BeginFrame(0.100f);
    stats.EndFrame(100.0f);

    const PerformanceSnapshot& snapshot = stats.GetSnapshot();
    EXPECT_NEAR(snapshot.frame_time_ms, 10.9f, 0.001f);
    EXPECT_NEAR(snapshot.raw_frame_time_ms, 100.0f, 0.001f);
    EXPECT_NEAR(snapshot.fps, 1000.0f / snapshot.frame_time_ms, 0.001f);
    EXPECT_LT(snapshot.fps, 100.0f);
}

TEST(PerformanceStatsTest, RawFrameTimeIsNotSmoothed) {
    PerformanceStats stats({.smoothing_factor = 0.25f});

    stats.BeginFrame(0.010f);
    stats.EndFrame(1.0f);
    EXPECT_NEAR(stats.GetSnapshot().raw_frame_time_ms, 10.0f, 0.001f);

    stats.BeginFrame(0.250f);
    stats.EndFrame(1.0f);
    EXPECT_NEAR(stats.GetSnapshot().raw_frame_time_ms, 250.0f, 0.001f);
    EXPECT_NE(stats.GetSnapshot().raw_frame_time_ms,
              stats.GetSnapshot().frame_time_ms);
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

TEST(PerformanceStatsTest, MemorySnapshotsArePublishedAtFrameEnd) {
    PerformanceStats stats;
    CPUMemorySnapshot cpu;
    cpu.process_metrics_available = true;
    cpu.process_resident_bytes = 1234;
    cpu.tracked_live_bytes = 567;
    RHIMemorySnapshot gpu;
    gpu.available = true;
    gpu.usage_bytes = 4096;
    gpu.budget_bytes = 8192;

    stats.BeginFrame(1.0f / 60.0f);
    stats.SetMemorySnapshots(cpu, gpu);
    stats.EndFrame(1.0f);

    EXPECT_TRUE(stats.GetSnapshot().cpu_memory.process_metrics_available);
    EXPECT_EQ(stats.GetSnapshot().cpu_memory.process_resident_bytes, 1234u);
    EXPECT_EQ(stats.GetSnapshot().cpu_memory.tracked_live_bytes, 567u);
    EXPECT_TRUE(stats.GetSnapshot().gpu_memory.available);
    EXPECT_EQ(stats.GetSnapshot().gpu_memory.usage_bytes, 4096u);
    EXPECT_EQ(stats.GetSnapshot().gpu_memory.budget_bytes, 8192u);
}

TEST(PerformanceStatsTest, RenderGraphPassPublishesAttributedDrawWork) {
    PerformanceStats stats;
    stats.BeginFrame(1.0f / 60.0f);
    stats.RecordDrawCalls(7, 321, PerformanceDrawCategory::Scene);
    EXPECT_EQ(stats.GetCurrentDrawCallCount(), 7u);
    EXPECT_EQ(stats.GetCurrentTriangleCount(), 321u);
    stats.RecordRenderGraphPass("Opaque", "scene.opaque", 2, 5, 0.75);
    stats.RecordDrawCalls(2, 40, PerformanceDrawCategory::Other);
    stats.RecordRenderGraphPass("Present", "present", 3, 6, 0.1);
    stats.EndFrame(1.0f);

    const auto& passes = stats.GetSnapshot().render_graph_pass_timings;
    ASSERT_EQ(passes.size(), 2u);
    EXPECT_EQ(passes[0].draw_calls, 7u);
    EXPECT_EQ(passes[0].triangles, 321u);
    EXPECT_EQ(passes[1].draw_calls, 2u);
    EXPECT_EQ(passes[1].triangles, 40u);
}

}  // namespace
}  // namespace leisure
