#include "core/frame_scheduler.h"
#include <leisure/core/camera.h>
#include <leisure/core/engine.h>

#include <string>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

struct PhaseProfileSample {
    FramePhase phase = FramePhase::ToolUI;
    double cpu_time_ms = 0.0;
};

void RecordPhaseProfile(FramePhase phase, double cpu_time_ms, void* context) {
    auto& samples =
        *static_cast<std::vector<PhaseProfileSample>*>(context);
    samples.push_back(PhaseProfileSample{
        .phase = phase,
        .cpu_time_ms = cpu_time_ms,
    });
}

TEST(FrameSchedulerTest, ExecuteRunsStepsInOrder) {
    FrameScheduler scheduler;
    std::vector<std::string> phases;
    const std::vector<FramePhaseStep> steps = {
        {FramePhase::ToolUI,
         [](void* context) {
             auto& phases =
                 *static_cast<std::vector<std::string>*>(context);
             phases.push_back("tool");
             return true;
         },
         &phases},
        {FramePhase::ApplicationUpdate,
         [](void* context) {
             auto& phases =
                 *static_cast<std::vector<std::string>*>(context);
             phases.push_back("app");
             return true;
         },
         &phases},
        {FramePhase::UserUpdate,
         [](void* context) {
             auto& phases =
                 *static_cast<std::vector<std::string>*>(context);
             phases.push_back("user");
             return true;
         },
         &phases},
    };

    EXPECT_TRUE(scheduler.Execute(steps));
    EXPECT_EQ(phases, (std::vector<std::string>{"tool", "app", "user"}));
}

TEST(FrameSchedulerTest, ExecuteStopsAtFirstFailedStep) {
    FrameScheduler scheduler;
    std::vector<std::string> phases;
    const std::vector<FramePhaseStep> steps = {
        {FramePhase::ToolUI,
         [](void* context) {
             auto& phases =
                 *static_cast<std::vector<std::string>*>(context);
             phases.push_back("tool");
             return true;
         },
         &phases},
        {FramePhase::Physics,
         [](void* context) {
             auto& phases =
                 *static_cast<std::vector<std::string>*>(context);
             phases.push_back("physics");
             return false;
         },
         &phases},
        {FramePhase::RenderGraphSetup,
         [](void* context) {
             auto& phases =
                 *static_cast<std::vector<std::string>*>(context);
             phases.push_back("graph");
             return true;
         },
         &phases},
    };

    EXPECT_FALSE(scheduler.Execute(steps));
    EXPECT_EQ(phases, (std::vector<std::string>{"tool", "physics"}));
}

TEST(FrameSchedulerTest, ExecuteSkipsEmptyCallbacks) {
    FrameScheduler scheduler;
    int calls = 0;
    const std::vector<FramePhaseStep> steps = {
        {FramePhase::ToolUI, {}},
        {FramePhase::SceneUpdateAndExtraction,
         [](void* context) {
             ++(*static_cast<int*>(context));
             return true;
         },
         &calls},
    };

    EXPECT_TRUE(scheduler.Execute(steps));
    EXPECT_EQ(calls, 1);
}

TEST(FrameSchedulerTest, ExecuteProfilesCompletedStepsInOrder) {
    FrameScheduler scheduler;
    std::vector<PhaseProfileSample> samples;
    int calls = 0;
    const std::vector<FramePhaseStep> steps = {
        {FramePhase::ToolUI,
         [](void* context) {
             ++(*static_cast<int*>(context));
             return true;
         },
         &calls},
        {FramePhase::RenderFrame,
         [](void* context) {
             ++(*static_cast<int*>(context));
             return true;
         },
         &calls},
    };

    EXPECT_TRUE(scheduler.Execute(
        steps,
        FramePhaseProfileSink{.record = &RecordPhaseProfile,
                              .context = &samples}));

    EXPECT_EQ(calls, 2);
    ASSERT_EQ(samples.size(), 2u);
    EXPECT_EQ(samples[0].phase, FramePhase::ToolUI);
    EXPECT_EQ(samples[1].phase, FramePhase::RenderFrame);
    EXPECT_GE(samples[0].cpu_time_ms, 0.0);
    EXPECT_GE(samples[1].cpu_time_ms, 0.0);
}

TEST(FrameSchedulerTest, ExecuteProfilesEmptyCallbacks) {
    FrameScheduler scheduler;
    std::vector<PhaseProfileSample> samples;
    const std::vector<FramePhaseStep> steps = {
        {FramePhase::ToolUI, {}},
    };

    EXPECT_TRUE(scheduler.Execute(
        steps,
        FramePhaseProfileSink{.record = &RecordPhaseProfile,
                              .context = &samples}));

    ASSERT_EQ(samples.size(), 1u);
    EXPECT_EQ(samples[0].phase, FramePhase::ToolUI);
}

TEST(FrameSchedulerTest, ExecuteProfilesFailedStepBeforeStopping) {
    FrameScheduler scheduler;
    std::vector<PhaseProfileSample> samples;
    const std::vector<FramePhaseStep> steps = {
        {FramePhase::ToolUI,
         [](void*) {
             return true;
         }},
        {FramePhase::Physics,
         [](void*) {
             return false;
         }},
        {FramePhase::RenderFrame,
         [](void*) {
             return true;
         }},
    };

    EXPECT_FALSE(scheduler.Execute(
        steps,
        FramePhaseProfileSink{.record = &RecordPhaseProfile,
                              .context = &samples}));

    ASSERT_EQ(samples.size(), 2u);
    EXPECT_EQ(samples[0].phase, FramePhase::ToolUI);
    EXPECT_EQ(samples[1].phase, FramePhase::Physics);
}

TEST(FrameSchedulerTest, FramePhaseNameReturnsStableLabels) {
    EXPECT_EQ(FramePhaseName(FramePhase::InputBeginFrame),
              "InputBeginFrame");
    EXPECT_EQ(FramePhaseName(FramePhase::PlatformEvents),
              "PlatformEvents");
    EXPECT_EQ(FramePhaseName(FramePhase::InputUpdate), "InputUpdate");
    EXPECT_EQ(FramePhaseName(FramePhase::FrameTiming), "FrameTiming");
    EXPECT_EQ(FramePhaseName(FramePhase::BeginFrameStats),
              "BeginFrameStats");
    EXPECT_EQ(FramePhaseName(FramePhase::AudioUpdate), "AudioUpdate");
    EXPECT_EQ(FramePhaseName(FramePhase::WaitForFrameSlot),
              "WaitForFrameSlot");
    EXPECT_EQ(FramePhaseName(FramePhase::AcquireSwapchainImage),
              "AcquireSwapchainImage");
    EXPECT_EQ(FramePhaseName(FramePhase::BeginCommandRecording),
              "BeginCommandRecording");
    EXPECT_EQ(FramePhaseName(FramePhase::ToolUI), "ToolUI");
    EXPECT_EQ(FramePhaseName(FramePhase::ApplicationUpdate),
              "ApplicationUpdate");
    EXPECT_EQ(FramePhaseName(FramePhase::UserUpdate), "UserUpdate");
    EXPECT_EQ(FramePhaseName(FramePhase::Physics), "Physics");
    EXPECT_EQ(FramePhaseName(FramePhase::SceneUpdateAndExtraction),
              "SceneUpdateAndExtraction");
    EXPECT_EQ(FramePhaseName(FramePhase::OverlayBuild), "OverlayBuild");
    EXPECT_EQ(FramePhaseName(FramePhase::RenderGraphSetup),
              "RenderGraphSetup");
    EXPECT_EQ(FramePhaseName(FramePhase::RenderFrame), "RenderFrame");
    EXPECT_EQ(FramePhaseName(FramePhase::EndCommandRecording),
              "EndCommandRecording");
    EXPECT_EQ(FramePhaseName(FramePhase::SubmitFrame), "SubmitFrame");
    EXPECT_EQ(FramePhaseName(FramePhase::CaptureScreenshot),
              "CaptureScreenshot");
    EXPECT_EQ(FramePhaseName(FramePhase::PresentFrame), "PresentFrame");
    EXPECT_EQ(FramePhaseName(FramePhase::EndFrameStats), "EndFrameStats");
    EXPECT_EQ(FramePhaseName(FramePhase::AdvanceFrame), "AdvanceFrame");
}

TEST(FrameSchedulerTest, FixedStepPolicyAccumulatesPartialFrames) {
    FrameFixedStepState state;
    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.25f;
    policy.max_steps_per_frame = 4;

    FrameFixedStepResult result =
        AccumulateFixedSteps(&state, 0.10f, policy);

    EXPECT_EQ(result.step_count, 0u);
    EXPECT_FLOAT_EQ(result.fixed_delta_time, 0.25f);
    EXPECT_FLOAT_EQ(result.clamped_delta_time, 0.10f);
    EXPECT_FLOAT_EQ(result.consumed_time, 0.0f);
    EXPECT_FLOAT_EQ(state.accumulator, 0.10f);
    EXPECT_FLOAT_EQ(result.interpolation_alpha, 0.4f);
    EXPECT_FALSE(result.dropped_time);

    result = AccumulateFixedSteps(&state, 0.15f, policy);

    EXPECT_EQ(result.step_count, 1u);
    EXPECT_FLOAT_EQ(result.consumed_time, 0.25f);
    EXPECT_NEAR(state.accumulator, 0.0f, 0.00001f);
    EXPECT_NEAR(result.interpolation_alpha, 0.0f, 0.00001f);
}

TEST(FrameSchedulerTest, FixedStepPolicyCapsStepsAndDropsExcessTime) {
    FrameFixedStepState state;
    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.1f;
    policy.max_steps_per_frame = 3;

    const FrameFixedStepResult result =
        AccumulateFixedSteps(&state, 10.0f, policy);

    EXPECT_EQ(result.step_count, 3u);
    EXPECT_FLOAT_EQ(result.consumed_time, 0.3f);
    EXPECT_TRUE(result.dropped_time);
    EXPECT_NEAR(state.accumulator, 0.0f, 0.00001f);
    EXPECT_NEAR(result.interpolation_alpha, 0.0f, 0.00001f);
}

TEST(FrameSchedulerTest, FixedStepPolicyKeepsLimitedRemainder) {
    FrameFixedStepState state;
    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.1f;
    policy.max_steps_per_frame = 2;
    policy.max_accumulated_time = 0.25f;

    const FrameFixedStepResult result =
        AccumulateFixedSteps(&state, 0.25f, policy);

    EXPECT_EQ(result.step_count, 2u);
    EXPECT_NEAR(state.accumulator, 0.05f, 0.00001f);
    EXPECT_NEAR(result.interpolation_alpha, 0.5f, 0.00001f);
    EXPECT_FALSE(result.dropped_time);
}

TEST(FrameSchedulerTest, FixedStepPolicyClampsNegativeDeltaTime) {
    FrameFixedStepState state;
    state.accumulator = 0.05f;

    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.1f;

    const FrameFixedStepResult result =
        AccumulateFixedSteps(&state, -1.0f, policy);

    EXPECT_EQ(result.step_count, 0u);
    EXPECT_FLOAT_EQ(result.clamped_delta_time, 0.0f);
    EXPECT_FLOAT_EQ(state.accumulator, 0.05f);
    EXPECT_FLOAT_EQ(result.interpolation_alpha, 0.5f);
}

TEST(FrameSchedulerTest, FixedStepPolicyHandlesNullState) {
    const FrameFixedStepResult result =
        AccumulateFixedSteps(nullptr, 1.0f);

    EXPECT_EQ(result.step_count, 0u);
    EXPECT_FLOAT_EQ(result.fixed_delta_time, 0.0f);
    EXPECT_FLOAT_EQ(result.interpolation_alpha, 0.0f);
}

TEST(FrameSchedulerTest, FixedStepPlanRunsManualStepBeforeAutomatic) {
    FrameFixedStepState state;
    state.accumulator = 0.08f;

    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.1f;
    policy.max_steps_per_frame = 4;

    const FrameFixedStepPlan plan = PlanFixedSteps(
        &state,
        FrameFixedStepPlanRequest{
            .delta_time = 0.25f,
            .manual_step_requests = 2,
            .automatic_enabled = true,
            .policy = policy,
        });

    EXPECT_EQ(plan.step_count, 1u);
    EXPECT_FLOAT_EQ(plan.fixed_delta_time, 0.1f);
    EXPECT_EQ(plan.remaining_manual_step_requests, 1u);
    EXPECT_TRUE(plan.used_manual_step);
    EXPECT_EQ(plan.automatic_result.step_count, 0u);
    EXPECT_FLOAT_EQ(state.accumulator, 0.08f);
}

TEST(FrameSchedulerTest, FixedStepPlanSkipsAutomaticWhenDisabled) {
    FrameFixedStepState state;
    state.accumulator = 0.05f;

    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.1f;

    const FrameFixedStepPlan plan = PlanFixedSteps(
        &state,
        FrameFixedStepPlanRequest{
            .delta_time = 0.3f,
            .automatic_enabled = false,
            .policy = policy,
        });

    EXPECT_EQ(plan.step_count, 0u);
    EXPECT_FLOAT_EQ(plan.fixed_delta_time, 0.1f);
    EXPECT_EQ(plan.remaining_manual_step_requests, 0u);
    EXPECT_FALSE(plan.used_manual_step);
    EXPECT_EQ(plan.automatic_result.step_count, 0u);
    EXPECT_FLOAT_EQ(state.accumulator, 0.05f);
}

TEST(FrameSchedulerTest, FixedStepPlanAccumulatesAutomaticSteps) {
    FrameFixedStepState state;
    state.accumulator = 0.05f;

    FrameFixedStepPolicy policy;
    policy.fixed_time_step = 0.1f;
    policy.max_steps_per_frame = 4;

    const FrameFixedStepPlan plan = PlanFixedSteps(
        &state,
        FrameFixedStepPlanRequest{
            .delta_time = 0.25f,
            .automatic_enabled = true,
            .policy = policy,
        });

    EXPECT_EQ(plan.step_count, 3u);
    EXPECT_FLOAT_EQ(plan.fixed_delta_time, 0.1f);
    EXPECT_EQ(plan.remaining_manual_step_requests, 0u);
    EXPECT_FALSE(plan.used_manual_step);
    EXPECT_EQ(plan.automatic_result.step_count, 3u);
    EXPECT_NEAR(plan.automatic_result.consumed_time, 0.3f, 0.00001f);
    EXPECT_NEAR(state.accumulator, 0.0f, 0.00001f);
}

}  // namespace

TEST(EnginePublicApiTest, FrameRateLimitCanChangeBeforeInitialization) {
    Engine engine;
    EXPECT_DOUBLE_EQ(engine.GetFrameRateLimit(), 0.0);
    engine.SetFrameRateLimit(144.0);
    EXPECT_DOUBLE_EQ(engine.GetFrameRateLimit(), 144.0);
    engine.SetFrameRateLimit(59.94);
    EXPECT_DOUBLE_EQ(engine.GetFrameRateLimit(), 59.94);
    engine.SetFrameRateLimit(-1.0);
    EXPECT_DOUBLE_EQ(engine.GetFrameRateLimit(), 0.0);
    engine.SetFrameRateLimit(std::numeric_limits<double>::infinity());
    EXPECT_DOUBLE_EQ(engine.GetFrameRateLimit(), 0.0);
}

TEST(EnginePublicApiTest, PresentationAndFrameLimitDefaultsAreIndependent) {
    const EngineConfig config;

    EXPECT_EQ(config.presentation_policy, PresentationPolicy::Synchronized);
    EXPECT_DOUBLE_EQ(config.frame_rate_limit, 0.0);
}

TEST(CameraControllerTest, SceneUpdateTracksTransformTargetAutomatically) {
    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 0.0f, 5.0f);
    Camera camera(camera_config);
    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::ThirdPerson;
    controller_config.third_person_target_offset = Vec3(0.0f);

    Transform target;
    target.SetPosition(Vec3(2.0f, 1.0f, -3.0f));
    target.Update();
    SceneNode controller_node("camera_controller");
    CameraController* controller =
        controller_node.AddScript<CameraController>(
            &camera, controller_config);
    controller->SetDistance(5.0f);
    controller->SetTarget(target);
    controller_node.Update(0.0f);

    EXPECT_EQ(controller->GetTargetTransform(), &target);
    EXPECT_NEAR(Length(camera.GetPosition() - target.GetWorldPosition()),
                5.0f, 0.0001f);

    target.SetPosition(Vec3(-4.0f, 2.0f, 6.0f));
    target.Update();
    controller_node.Update(0.0f);
    EXPECT_NEAR(Length(camera.GetPosition() - target.GetWorldPosition()),
                5.0f, 0.0001f);
}
}  // namespace leisure
