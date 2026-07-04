#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace leisure {

enum class FramePhase {
    InputBeginFrame,
    PlatformEvents,
    InputUpdate,
    FrameTiming,
    BeginFrameStats,
    AudioUpdate,
    WaitForFrameSlot,
    AcquireSwapchainImage,
    BeginCommandRecording,
    ToolUI,
    ApplicationUpdate,
    UserUpdate,
    Physics,
    SceneUpdateAndExtraction,
    OverlayBuild,
    RenderGraphSetup,
    RenderFrame,
    EndCommandRecording,
    SubmitFrame,
    CaptureScreenshot,
    PresentFrame,
    EndFrameStats,
    AdvanceFrame,
};

using FramePhaseCallback = bool (*)(void*);
using FramePhaseProfileCallback =
    void (*)(FramePhase phase, double cpu_time_ms, void* context);

struct FramePhaseStep {
    FramePhase phase = FramePhase::ToolUI;
    FramePhaseCallback execute = nullptr;
    void* context = nullptr;
    bool log_failure = true;
};

struct FramePhaseProfileSink {
    FramePhaseProfileCallback record = nullptr;
    void* context = nullptr;
};

class FrameScheduler {
public:
    bool Execute(std::span<const FramePhaseStep> steps) const;
    bool Execute(std::span<const FramePhaseStep> steps,
                 FramePhaseProfileSink profile_sink) const;
};

struct FrameFixedStepPolicy {
    float fixed_time_step = 1.0f / 60.0f;
    uint32_t max_steps_per_frame = 4;
    float max_accumulated_time = 0.0f;
};

struct FrameFixedStepState {
    float accumulator = 0.0f;
};

struct FrameFixedStepResult {
    uint32_t step_count = 0;
    float fixed_delta_time = 0.0f;
    float interpolation_alpha = 0.0f;
    float consumed_time = 0.0f;
    float clamped_delta_time = 0.0f;
    bool dropped_time = false;
};

struct FrameFixedStepPlanRequest {
    float delta_time = 0.0f;
    uint32_t manual_step_requests = 0;
    bool automatic_enabled = true;
    FrameFixedStepPolicy policy = {};
};

struct FrameFixedStepPlan {
    uint32_t step_count = 0;
    float fixed_delta_time = 0.0f;
    uint32_t remaining_manual_step_requests = 0;
    bool used_manual_step = false;
    FrameFixedStepResult automatic_result;
};

FrameFixedStepResult AccumulateFixedSteps(
    FrameFixedStepState* state,
    float delta_time,
    FrameFixedStepPolicy policy = {});

FrameFixedStepPlan PlanFixedSteps(
    FrameFixedStepState* state,
    const FrameFixedStepPlanRequest& request);

std::string_view FramePhaseName(FramePhase phase);

}  // namespace leisure
