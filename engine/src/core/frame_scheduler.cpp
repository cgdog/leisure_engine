#include "core/frame_scheduler.h"

#include <algorithm>
#include <chrono>

#include <leisure/core/logger.h>

namespace leisure {

bool FrameScheduler::Execute(std::span<const FramePhaseStep> steps) const {
    return Execute(steps, {});
}

bool FrameScheduler::Execute(
    std::span<const FramePhaseStep> steps,
    FramePhaseProfileSink profile_sink) const {
    for (const FramePhaseStep& step : steps) {
        const auto phase_start = std::chrono::high_resolution_clock::now();
        const bool success = !step.execute || step.execute(step.context);
        const auto phase_end = std::chrono::high_resolution_clock::now();
        if (profile_sink.record) {
            const double cpu_time_ms =
                std::chrono::duration<double, std::milli>(
                    phase_end - phase_start).count();
            profile_sink.record(
                step.phase, cpu_time_ms, profile_sink.context);
        }
        if (!success) {
            if (step.log_failure) {
                LOG_ERROR("Frame phase failed: {}", FramePhaseName(step.phase));
            }
            return false;
        }
    }
    return true;
}

FrameFixedStepResult AccumulateFixedSteps(
    FrameFixedStepState* state,
    float delta_time,
    FrameFixedStepPolicy policy) {
    FrameFixedStepResult result;
    if (!state) {
        return result;
    }

    const float fixed_time_step =
        std::max(policy.fixed_time_step, 0.0001f);
    const uint32_t max_steps_per_frame =
        std::max(policy.max_steps_per_frame, 1u);
    const float max_accumulated_time =
        policy.max_accumulated_time > 0.0f ?
            policy.max_accumulated_time :
            fixed_time_step * static_cast<float>(max_steps_per_frame);

    result.fixed_delta_time = fixed_time_step;
    result.clamped_delta_time = std::max(delta_time, 0.0f);
    state->accumulator += result.clamped_delta_time;
    if (state->accumulator > max_accumulated_time) {
        state->accumulator = max_accumulated_time;
        result.dropped_time = true;
    }

    while (result.step_count < max_steps_per_frame &&
           state->accumulator + 0.000001f >= fixed_time_step) {
        ++result.step_count;
        result.consumed_time += fixed_time_step;
        state->accumulator -= fixed_time_step;
    }

    state->accumulator = std::max(state->accumulator, 0.0f);
    result.interpolation_alpha =
        std::clamp(state->accumulator / fixed_time_step, 0.0f, 1.0f);
    return result;
}

FrameFixedStepPlan PlanFixedSteps(
    FrameFixedStepState* state,
    const FrameFixedStepPlanRequest& request) {
    FrameFixedStepPlan plan;
    plan.remaining_manual_step_requests = request.manual_step_requests;

    const float fixed_time_step =
        std::max(request.policy.fixed_time_step, 0.0001f);
    plan.fixed_delta_time = fixed_time_step;

    if (request.manual_step_requests > 0) {
        plan.step_count = 1;
        plan.remaining_manual_step_requests =
            request.manual_step_requests - 1;
        plan.used_manual_step = true;
        return plan;
    }

    if (!request.automatic_enabled) {
        return plan;
    }

    plan.automatic_result =
        AccumulateFixedSteps(state, request.delta_time, request.policy);
    plan.step_count = plan.automatic_result.step_count;
    plan.fixed_delta_time = plan.automatic_result.fixed_delta_time;
    return plan;
}

std::string_view FramePhaseName(FramePhase phase) {
    switch (phase) {
        case FramePhase::InputBeginFrame:
            return "InputBeginFrame";
        case FramePhase::PlatformEvents:
            return "PlatformEvents";
        case FramePhase::InputUpdate:
            return "InputUpdate";
        case FramePhase::FrameTiming:
            return "FrameTiming";
        case FramePhase::BeginFrameStats:
            return "BeginFrameStats";
        case FramePhase::AudioUpdate:
            return "AudioUpdate";
        case FramePhase::WaitForFrameSlot:
            return "WaitForFrameSlot";
        case FramePhase::AcquireSwapchainImage:
            return "AcquireSwapchainImage";
        case FramePhase::BeginCommandRecording:
            return "BeginCommandRecording";
        case FramePhase::ToolUI:
            return "ToolUI";
        case FramePhase::ApplicationUpdate:
            return "ApplicationUpdate";
        case FramePhase::UserUpdate:
            return "UserUpdate";
        case FramePhase::Physics:
            return "Physics";
        case FramePhase::SceneUpdateAndExtraction:
            return "SceneUpdateAndExtraction";
        case FramePhase::OverlayBuild:
            return "OverlayBuild";
        case FramePhase::RenderGraphSetup:
            return "RenderGraphSetup";
        case FramePhase::RenderFrame:
            return "RenderFrame";
        case FramePhase::EndCommandRecording:
            return "EndCommandRecording";
        case FramePhase::SubmitFrame:
            return "SubmitFrame";
        case FramePhase::CaptureScreenshot:
            return "CaptureScreenshot";
        case FramePhase::PresentFrame:
            return "PresentFrame";
        case FramePhase::EndFrameStats:
            return "EndFrameStats";
        case FramePhase::AdvanceFrame:
            return "AdvanceFrame";
    }
    return "Unknown";
}

}  // namespace leisure
