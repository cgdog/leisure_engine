#include "core/frame_scheduler.h"
#include "core/gpu_frame_trace.h"
#include "core/session_display_policy.h"
#include "core/transparent_presentation_policy.h"
#include "core/window_reveal_startup_policy.h"
#include <leisure/core/camera.h>
#include <leisure/core/engine.h>

#include <string>
#include <cmath>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(GpuFrameTrace, TakesTheShortestSignedDistanceAcrossCounterWrap) {
    EXPECT_EQ(detail::SignedDeviceTickDifference(3, 251, 8), 8.0);
    EXPECT_EQ(detail::SignedDeviceTickDifference(251, 3, 8), -8.0);
    EXPECT_EQ(detail::SignedDeviceTickDifference(1, UINT64_MAX, 64), 2.0);
    EXPECT_EQ(detail::SignedDeviceTickDifference(UINT64_MAX, 1, 64), -2.0);
    EXPECT_EQ(detail::SignedDeviceTickDifference(0, 0, 64), 0.0);
    EXPECT_FALSE(detail::SignedDeviceTickDifference(128, 0, 8));
    EXPECT_FALSE(detail::SignedDeviceTickDifference(1, 0, 0));
    EXPECT_FALSE(detail::SignedDeviceTickDifference(1, 0, 65));
}

TEST(SessionDisplaySuspendTest, OptInAndExplicitOffAreBothRequired) {
    const EngineConfig defaults;
    EXPECT_FALSE(defaults.suspend_when_display_off);
    for (const auto state : {std::optional<SessionDisplayState>{},
                            std::optional{SessionDisplayState::On},
                            std::optional{SessionDisplayState::Dimmed},
                            std::optional{SessionDisplayState::Off}}) {
        EXPECT_FALSE(detail::ShouldSuspendForSessionDisplay(false, state));
    }
    EXPECT_FALSE(detail::ShouldSuspendForSessionDisplay(true, std::nullopt));
    EXPECT_FALSE(detail::ShouldSuspendForSessionDisplay(true, SessionDisplayState::On));
    EXPECT_FALSE(detail::ShouldSuspendForSessionDisplay(true, SessionDisplayState::Dimmed));
    EXPECT_TRUE(detail::ShouldSuspendForSessionDisplay(true, SessionDisplayState::Off));
}

TEST(EngineLifecycleTest, CreatedEngineRejectsTickAndShutdownIsIdempotent) {
    Engine engine;

    EXPECT_EQ(engine.GetState(), EngineState::Created);
    EXPECT_FALSE(engine.IsInitialized());
    EXPECT_FALSE(engine.Tick());
    EXPECT_EQ(engine.GetState(), EngineState::Created);

    engine.Shutdown();
    EXPECT_EQ(engine.GetState(), EngineState::Stopped);
    EXPECT_FALSE(engine.IsInitialized());
    engine.Shutdown();
    EXPECT_EQ(engine.GetState(), EngineState::Stopped);
}

TEST(EngineLifecycleTest, InitializationStagesHaveStableDiagnosticNames) {
    EXPECT_EQ(ToString(EngineInitializationStage::None), "none");
    EXPECT_EQ(ToString(EngineInitializationStage::RuntimeServices),
              "runtime-services");
    EXPECT_EQ(ToString(EngineInitializationStage::UserInterfaces),
              "user-interfaces");
}

TEST(EngineLifecycleTest, InvalidInitializationRollsBackToStopped) {
    Engine engine;
    EngineConfig config;
    config.window_first_present_reveal_mode =
        FirstPresentRevealMode::ExternalOpaqueCover;
    config.window_reveal_after_first_present = false;

    const EngineInitializationResult result = engine.Initialize(config);
    EXPECT_FALSE(result);

    EXPECT_EQ(engine.GetState(), EngineState::Stopped);
    EXPECT_FALSE(engine.IsInitialized());
    EXPECT_FALSE(result.success);
    EXPECT_EQ(result.stage, EngineInitializationStage::Validation);
    EXPECT_FALSE(result.message.empty());
    EXPECT_EQ(engine.GetWindow(), nullptr);
    EXPECT_EQ(engine.GetDevice(), nullptr);
    EXPECT_EQ(engine.GetRenderer(), nullptr);
    EXPECT_EQ(engine.GetWorld(), nullptr);
    EXPECT_EQ(engine.GetScene(), nullptr);
    EXPECT_FALSE(engine.Tick());
}

TEST(ExternalCoverArmSchedulerTest,
     VerifiedRollbackRetriesAfterAnotherWarmupPresent) {
    EXPECT_EQ(detail::ResolveExternalCoverArmSchedulingAction(
                  FirstPresentRevealArmResult::RetryableFailure),
              detail::ExternalCoverArmSchedulingAction::
                  RetryAfterNextWarmupPresent);
    EXPECT_EQ(detail::ResolveExternalCoverAfterPresent(false, true),
              detail::ExternalCoverPresentAction::ArmForNextFrame);
}

TEST(ExternalCoverArmSchedulerTest,
     SuccessfulRetryStillRequiresAFreshVisibleFrameBeforeHandoff) {
    EXPECT_EQ(detail::ResolveExternalCoverArmSchedulingAction(
                  FirstPresentRevealArmResult::Succeeded),
              detail::ExternalCoverArmSchedulingAction::
                  WaitForFreshVisibleFrame);
    EXPECT_FALSE(detail::ResolveExternalCoverVisibleFrameReady(true, false));
    EXPECT_TRUE(detail::ResolveExternalCoverVisibleFrameReady(true, true));
    EXPECT_EQ(detail::ResolveExternalCoverAfterPresent(true, true),
              detail::ExternalCoverPresentAction::Handoff);
}

TEST(ExternalCoverArmSchedulerTest, UnverifiedRollbackShutsDown) {
    EXPECT_EQ(detail::ResolveExternalCoverArmSchedulingAction(
                  FirstPresentRevealArmResult::FatalFailure),
              detail::ExternalCoverArmSchedulingAction::Shutdown);
}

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
    };

    EXPECT_TRUE(scheduler.Execute(steps));
    EXPECT_EQ(phases, (std::vector<std::string>{"tool", "app"}));
}

TEST(ApplicationCallbacksTest, DispatchesOneOwnedLifecycleBundle) {
    Engine engine;
    std::vector<std::string> calls;
    ApplicationCallbacks callbacks;
    callbacks.on_start = [&](Engine&) { calls.push_back("start"); };
    callbacks.on_update = [&](float) { calls.push_back("update"); };
    callbacks.on_close_request = [&]() {
        calls.push_back("close");
        return false;
    };
    callbacks.on_shutdown = [&](Engine&) { calls.push_back("shutdown"); };

    Application application(std::move(callbacks));
    application.OnStart(engine);
    application.OnUpdate(engine, 1.0f / 60.0f);
    EXPECT_FALSE(application.OnCloseRequest(engine));
    application.OnShutdown(engine);

    EXPECT_EQ(calls,
              (std::vector<std::string>{"start", "update", "close",
                                        "shutdown"}));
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

TEST(TransparentPresentationPolicyTest, CapabilityDoesNotEnablePresentation) {
    TransparentPresentationState state{
        .capable = true,
        .desired = false,
        .committed = false,
    };
    EXPECT_FALSE(state.desired);
    EXPECT_FALSE(state.committed);
    EXPECT_EQ(state.transition,
              TransparentPresentationTransitionResult::None);
}

TEST(TransparentPresentationPolicyTest,
     DefersOnlyDecoratedWindowsD3D12AlphaComposition) {
    EXPECT_TRUE(
        detail::ShouldDeferInitialWindowDecorationForAlphaComposition(
            true, true, true));
    EXPECT_FALSE(
        detail::ShouldDeferInitialWindowDecorationForAlphaComposition(
            false, true, true));
    EXPECT_FALSE(
        detail::ShouldDeferInitialWindowDecorationForAlphaComposition(
            true, false, true));
    EXPECT_FALSE(
        detail::ShouldDeferInitialWindowDecorationForAlphaComposition(
            true, true, false));
}

TEST(TransparentPresentationPolicyTest, RequestCommitsOnlyAfterResolution) {
    TransparentPresentationState state{
        .capable = true,
        .desired = false,
        .committed = false,
    };
    const auto queued = detail::QueueTransparentPresentation(state, true);
    EXPECT_EQ(queued.result,
              TransparentPresentationRequestResult::Queued);
    EXPECT_TRUE(queued.state.desired);
    EXPECT_FALSE(queued.state.committed);
    EXPECT_EQ(queued.state.transition,
              TransparentPresentationTransitionResult::Pending);

    const auto committed = detail::ResolveTransparentPresentation(
        queued.state, queued.state.requested_generation, true);
    EXPECT_TRUE(committed.committed);
    EXPECT_EQ(committed.completed_generation,
              queued.state.requested_generation);
    EXPECT_EQ(committed.transition,
              TransparentPresentationTransitionResult::Succeeded);
}

TEST(TransparentPresentationPolicyTest, FailureRollsDesiredBackWithoutFakeCommit) {
    TransparentPresentationState state{
        .capable = true,
        .desired = false,
        .committed = false,
    };
    state = detail::QueueTransparentPresentation(state, true).state;
    state = detail::ResolveTransparentPresentation(
        state, state.requested_generation, false);
    EXPECT_FALSE(state.desired);
    EXPECT_FALSE(state.committed);
    EXPECT_EQ(state.transition,
              TransparentPresentationTransitionResult::Failed);
}

TEST(TransparentPresentationPolicyTest, UnsupportedRequestIsObservable) {
    const auto decision = detail::QueueTransparentPresentation(
        TransparentPresentationState{}, true);
    EXPECT_EQ(decision.result,
              TransparentPresentationRequestResult::Unavailable);
    EXPECT_FALSE(decision.state.desired);
    EXPECT_FALSE(decision.state.committed);
    EXPECT_EQ(decision.state.completed_generation,
              decision.state.requested_generation);
    EXPECT_EQ(decision.state.transition,
              TransparentPresentationTransitionResult::Failed);
}

TEST(TransparentPresentationPolicyTest, OppositeRequestCancelsPendingGeneration) {
    TransparentPresentationState state{
        .capable = true,
        .desired = false,
        .committed = false,
    };
    state = detail::QueueTransparentPresentation(state, true).state;
    const uint64_t first_generation = state.requested_generation;
    const auto canceled = detail::QueueTransparentPresentation(state, false);
    EXPECT_EQ(canceled.result,
              TransparentPresentationRequestResult::AlreadyCommitted);
    EXPECT_GT(canceled.state.requested_generation, first_generation);
    EXPECT_FALSE(canceled.state.desired);
    EXPECT_FALSE(canceled.state.committed);
    EXPECT_EQ(canceled.state.completed_generation,
              canceled.state.requested_generation);
}

TEST(TransparentPresentationPolicyTest, FailedReconfigureIsRecoverableOnlyAfterRestore) {
    EXPECT_EQ(detail::ClassifySwapchainReconfigureFailure(true),
              detail::SwapchainReconfigureFailureDisposition::PreviousStateRestored);
    EXPECT_EQ(detail::ClassifySwapchainReconfigureFailure(false),
              detail::SwapchainReconfigureFailureDisposition::FatalSwapchainLoss);
}

TEST(EnginePublicApiTest, PresentationAndFrameLimitDefaultsAreIndependent) {
    const EngineConfig config;

    EXPECT_EQ(config.presentation_policy, PresentationPolicy::Synchronized);
    EXPECT_DOUBLE_EQ(config.frame_rate_limit, 0.0);
    EXPECT_TRUE(config.cascaded_shadows.enable_caster_culling);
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

TEST(CameraControllerTest, PresetSynchronizationAndExtremeInputStayFinite) {
    Camera camera(Camera::Config{});
    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.min_distance = 2.2f;
    controller_config.max_distance = 7.5f;
    controller_config.min_pitch = Radians(-80.0f);
    controller_config.max_pitch = Radians(80.0f);
    CameraController controller(&camera, controller_config);

    const Vec3 target(0.2f, -0.3f, -0.1f);
    camera.SetPosition(Vec3(1.5f, 0.8f, 4.0f));
    camera.LookAt(target);
    controller.SynchronizeOrbitPose(&camera, target);

    for (int iteration = 0; iteration < 100000; ++iteration) {
        const float sign = (iteration & 1) == 0 ? 1.0f : -1.0f;
        controller.ProcessMouseMovement(sign * 10000.0f,
                                        -sign * 7000.0f);
        controller.ProcessScroll(sign * 100.0f);
        controller.Update(1.0f / 60.0f);
    }

    const Vec3 position = camera.GetPosition();
    const Vec3 rotation = camera.GetRotation();
    EXPECT_TRUE(std::isfinite(position.x));
    EXPECT_TRUE(std::isfinite(position.y));
    EXPECT_TRUE(std::isfinite(position.z));
    EXPECT_TRUE(std::isfinite(rotation.x));
    EXPECT_TRUE(std::isfinite(rotation.y));
    EXPECT_TRUE(std::isfinite(rotation.z));
    EXPECT_GE(controller.GetDistance(), controller_config.min_distance);
    EXPECT_LE(controller.GetDistance(), controller_config.max_distance);

    const Vec3 stable_position = camera.GetPosition();
    controller.ProcessMouseMovement(
        std::numeric_limits<float>::infinity(), 1.0f);
    controller.ProcessScroll(std::numeric_limits<float>::quiet_NaN());
    controller.SetDistance(std::numeric_limits<float>::quiet_NaN());
    controller.Update(std::numeric_limits<float>::infinity());
    EXPECT_EQ(camera.GetPosition(), stable_position);
}
}  // namespace leisure
