#include "leisure/core/engine.h"
#include "core/frame_scheduler.h"
#include "core/gpu_frame_trace.h"
#include "core/platform_event_diagnostics.h"
#include "core/session_display_policy.h"
#include "core/startup_trace.h"
#include "core/utf8_path.h"
#include "core/transparent_presentation_policy.h"
#include "core/window_reveal_startup_policy.h"
#include "core/external_cover_handoff_policy.h"
#include "leisure/core/application.h"
#include "leisure/core/render_asset_manager.h"
#include "leisure/core/resource_manager.h"
#include "leisure/events/application_events.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_factory.h"
#include "render/renderer_impl.h"
#include "leisure/scene/mesh_renderer.h"
#include "leisure/ui/performance_stats_ui.h"
#include "render/cascaded_shadow_map.h"
#include "tooling/screenshot_writer.h"
#include "tooling/frame_capture_queue.h"
#include "ui/overlay_renderer.h"
#include "ui/tool_ui_backend.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <leisure/core/logger.h>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>

// JSPI suspends Run's C++ stack, including the caller-owned Application.
// Yield between ticks so the browser can present the canvas and dispatch input.
EM_ASYNC_JS(double, WaitForWebFrame, (double earliest_ms), {
  let now;
  do {
    now = await new Promise(requestAnimationFrame);
  } while (now + 0.5 < earliest_ms);
  return now;
});

EM_JS(void, ReportWebFailure, (const char* description), {
  const message = UTF8ToString(description);
  console.error(message);
  if (typeof Module['onAbort'] === "function") {
    Module['onAbort'](message);
  }
});
#endif

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <timeapi.h>
#endif

namespace leisure {
namespace {
const char* FirstPresentHandoffResultName(
    FirstPresentHandoffResult result) {
  switch (result) {
    case FirstPresentHandoffResult::Completed:
      return "completed";
    case FirstPresentHandoffResult::CoverRestored:
      return "cover_restored";
    case FirstPresentHandoffResult::MainPreserved:
      return "main_preserved";
    case FirstPresentHandoffResult::Failed:
      return "failed";
  }
  return "unknown";
}

#if defined(_WIN32)
constexpr bool kDeferWindowsShellIntegrationsForFirstPresent = true;
#else
constexpr bool kDeferWindowsShellIntegrationsForFirstPresent = false;
#endif

RHINativeSurface ToRHINativeSurface(const WindowNativeHandle &window_handle) {
  RHINativeSurface surface;
  surface.handle = window_handle.handle;
  switch (window_handle.type) {
  case WindowNativeHandleType::GLFW:
    surface.type = RHINativeSurfaceType::GLFW;
    break;
  case WindowNativeHandleType::MacOSMetalLayer:
    surface.type = RHINativeSurfaceType::MacOSMetalLayer;
    break;
  case WindowNativeHandleType::WebCanvas:
    surface.type = RHINativeSurfaceType::WebCanvas;
    break;
  case WindowNativeHandleType::Unknown:
  default:
    surface.type = RHINativeSurfaceType::Unknown;
    break;
  }
  return surface;
}

#if defined(_WIN32)
class ScopedWindowsTimerResolution {
public:
  ~ScopedWindowsTimerResolution() { Disable(); }

  void Disable() {
    if (active_) {
      timeEndPeriod(kResolutionMilliseconds);
      active_ = false;
    }
  }

  void Enable() {
    if (!active_) {
      active_ =
          timeBeginPeriod(kResolutionMilliseconds) == TIMERR_NOERROR;
    }
  }

private:
  static constexpr UINT kResolutionMilliseconds = 1;
  bool active_ = false;
};
#endif

} // namespace

struct Engine::FrameRunContext {
  struct PhaseTiming {
    FramePhase phase = FramePhase::ToolUI;
    double cpu_time_ms = 0.0;
  };

  Engine *engine = nullptr;
  std::chrono::high_resolution_clock::time_point *last_time = nullptr;
  float delta_time = 0.0f;
  uint32_t max_frames = 0;
  uint32_t *image_index = nullptr;
  IRHICommandBuffer *command_buffer = nullptr;
  std::chrono::high_resolution_clock::time_point cpu_frame_start;
  RenderFrameData *frame_data = nullptr;
  RenderGraph *render_graph = nullptr;
  RHIAcquiredImage acquired_image;
  std::vector<PhaseTiming> phase_timings;
  double window_update_ms = 0.0;
  double presentation_changes_ms = 0.0;
  bool presentation_changes_measured = false;
  bool rendering_suspended = false;
  bool first_present_reveal_armed = false;

  static std::array<FramePhaseStep, 22> BuildFrameSteps(
      FrameRunContext *context) {
    return {
        FramePhaseStep{FramePhase::InputBeginFrame,
                       &FrameRunContext::InputBeginFrameCallback, context},
        FramePhaseStep{FramePhase::PlatformEvents,
                       &FrameRunContext::PlatformEventsCallback, context, false},
        FramePhaseStep{FramePhase::FrameTiming,
                       &FrameRunContext::FrameTimingCallback, context},
        FramePhaseStep{FramePhase::BeginFrameStats,
                       &FrameRunContext::BeginFrameStatsCallback, context},
        FramePhaseStep{FramePhase::AudioUpdate,
                       &FrameRunContext::AudioUpdateCallback, context},
        FramePhaseStep{FramePhase::WaitForFrameSlot,
                       &FrameRunContext::WaitForFrameSlotCallback, context},
        FramePhaseStep{FramePhase::AcquireSwapchainImage,
                       &FrameRunContext::AcquireSwapchainImageCallback, context},
        FramePhaseStep{FramePhase::BeginCommandRecording,
                       &FrameRunContext::BeginCommandRecordingCallback, context},
        FramePhaseStep{FramePhase::ToolUI, &FrameRunContext::ToolUICallback,
                       context},
        FramePhaseStep{FramePhase::InputUpdate,
                       &FrameRunContext::InputUpdateCallback, context},
        FramePhaseStep{FramePhase::ApplicationUpdate,
                       &FrameRunContext::ApplicationUpdateCallback, context},
        FramePhaseStep{FramePhase::Physics, &FrameRunContext::PhysicsCallback,
                       context},
        FramePhaseStep{FramePhase::SceneUpdateAndExtraction,
                       &FrameRunContext::SceneUpdateAndExtractionCallback,
                       context},
        FramePhaseStep{FramePhase::OverlayBuild,
                       &FrameRunContext::OverlayBuildCallback, context},
        FramePhaseStep{FramePhase::RenderGraphSetup,
                       &FrameRunContext::RenderGraphSetupCallback, context},
        FramePhaseStep{FramePhase::RenderFrame,
                       &FrameRunContext::RenderFrameCallback, context},
        FramePhaseStep{FramePhase::EndCommandRecording,
                       &FrameRunContext::EndCommandRecordingCallback, context},
        FramePhaseStep{FramePhase::SubmitFrame,
                       &FrameRunContext::SubmitFrameCallback, context},
        FramePhaseStep{FramePhase::CaptureScreenshot,
                       &FrameRunContext::CaptureScreenshotCallback, context},
        FramePhaseStep{FramePhase::PresentFrame,
                       &FrameRunContext::PresentFrameCallback, context},
        FramePhaseStep{FramePhase::EndFrameStats,
                       &FrameRunContext::EndFrameStatsCallback, context},
        FramePhaseStep{FramePhase::AdvanceFrame,
                       &FrameRunContext::AdvanceFrameCallback, context},
    };
  }

  void HandleSuspendedFrame() {
    engine->first_frame_after_suspension_ = true;
    // A completed readback needs no drawable surface. Never acquire an
    // image or wait for an outstanding fence on a suspended tick.
    if (!engine->frame_captures_->Empty() && engine->frame_fence_)
      engine->frame_captures_->Poll(engine->frame_fence_->GetCompletedValue());
    if (engine->application_) {
      engine->application_->OnSuspendedTick(*engine);
    }
#if !defined(__EMSCRIPTEN__)
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
    *last_time = std::chrono::high_resolution_clock::now();
  }

  bool Execute() {
    const FrameScheduler frame_scheduler;
    const auto frame_steps = BuildFrameSteps(this);
    if (engine->performance_stats_) {
      phase_timings.clear();
      phase_timings.reserve(frame_steps.size());
    }
    const auto execute_steps =
        [this, &frame_scheduler](std::span<const FramePhaseStep> steps) {
          if (!engine->performance_stats_) {
            return frame_scheduler.Execute(steps);
          }
          return frame_scheduler.Execute(
              steps, FramePhaseProfileSink{
                         .record = &FrameRunContext::RecordPhaseProfile,
                         .context = this,
                     });
        };

    // Input state must begin before polling so callbacks produce this frame's
    // edges. Poll window events before any GPU wait/acquire, then stop the
    // frame successfully when a minimized surface has no drawable extent.
    // Continuing to acquire a minimized Vulkan swapchain can block the same
    // thread that must process the eventual restore message.
    constexpr size_t kPlatformStepCount = 2;
    const std::span<const FramePhaseStep> steps(frame_steps);
    if (!execute_steps(steps.first(kPlatformStepCount))) {
      return false;
    }
    if (rendering_suspended) {
      HandleSuspendedFrame();
      return true;
    }
    return execute_steps(steps.subspan(kPlatformStepCount));
  }

  static FrameRunContext &From(void *user_data) {
    return *static_cast<FrameRunContext *>(user_data);
  }

  static void RecordPhaseProfile(FramePhase phase, double cpu_time_ms,
                                 void *user_data) {
    From(user_data).phase_timings.push_back(PhaseTiming{
        .phase = phase,
        .cpu_time_ms = cpu_time_ms,
    });
  }

  static bool InputBeginFrameCallback(void *user_data) {
    return From(user_data).InputBeginFrame();
  }

  static bool PlatformEventsCallback(void *user_data) {
    return From(user_data).PlatformEvents();
  }

  static bool InputUpdateCallback(void *user_data) {
    return From(user_data).InputUpdate();
  }

  static bool FrameTimingCallback(void *user_data) {
    return From(user_data).FrameTiming();
  }

  static bool BeginFrameStatsCallback(void *user_data) {
    return From(user_data).BeginFrameStats();
  }

  static bool AudioUpdateCallback(void *user_data) {
    return From(user_data).AudioUpdate();
  }

  static bool WaitForFrameSlotCallback(void *user_data) {
    return From(user_data).WaitForFrameSlot();
  }

  static bool AcquireSwapchainImageCallback(void *user_data) {
    return From(user_data).AcquireSwapchainImage();
  }

  static bool BeginCommandRecordingCallback(void *user_data) {
    return From(user_data).BeginCommandRecording();
  }

  static bool ToolUICallback(void *user_data) {
    return From(user_data).ToolUI();
  }

  static bool ApplicationUpdateCallback(void *user_data) {
    return From(user_data).ApplicationUpdate();
  }

  static bool PhysicsCallback(void *user_data) {
    return From(user_data).Physics();
  }

  static bool SceneUpdateAndExtractionCallback(void *user_data) {
    return From(user_data).SceneUpdateAndExtraction();
  }

  static bool OverlayBuildCallback(void *user_data) {
    return From(user_data).OverlayBuild();
  }

  static bool RenderGraphSetupCallback(void *user_data) {
    return From(user_data).RenderGraphSetup();
  }

  static bool RenderFrameCallback(void *user_data) {
    return From(user_data).RenderFrame();
  }

  static bool EndCommandRecordingCallback(void *user_data) {
    return From(user_data).EndCommandRecording();
  }

  static bool SubmitFrameCallback(void *user_data) {
    return From(user_data).SubmitFrame();
  }

  static bool CaptureScreenshotCallback(void *user_data) {
    return From(user_data).CaptureScreenshot();
  }

  static bool PresentFrameCallback(void *user_data) {
    return From(user_data).PresentFrame();
  }

  static bool EndFrameStatsCallback(void *user_data) {
    return From(user_data).EndFrameStats();
  }

  static bool AdvanceFrameCallback(void *user_data) {
    return From(user_data).AdvanceFrame();
  }

  bool InputBeginFrame() {
    if (engine->input_system_) {
      engine->input_system_->BeginFrame();
    }
    return true;
  }

  bool PlatformEvents() {
    if (!detail::MeasurePlatformEventCall(
            engine->config_.platform_event_diagnostic_threshold_ms,
            engine->platform_event_diagnostic_sequence_, "window_update.normal",
            engine->performance_stats_ ? &window_update_ms : nullptr,
            [this] { return engine->window_->Update(); })) {
      engine->shutdown_requested_ = true;
      return false;
    }
    const bool display_off = detail::ShouldSuspendForSessionDisplay(
        engine->config_.suspend_when_display_off,
        engine->window_->QuerySessionDisplayState());
    if (display_off != engine->display_off_suspended_) {
      engine->display_off_suspended_ = display_off;
      // Transition-only runtime diagnostics remain available when Release
      // compiles general LOG_* macros out; the logger's runtime level applies.
      spdlog::info("Session display-off rendering gate {} "
               "next_frame_fence={} (normal submit attempt sequence; "
               "other suspension reasons remain independent)",
               display_off ? "entered" : "released",
               engine->next_frame_fence_value_);
    }
    rendering_suspended = display_off || engine->rendering_paused_ ||
                          engine->window_->IsMinimized() ||
                          engine->window_->GetFramebufferWidth() <= 0 ||
                          engine->window_->GetFramebufferHeight() <= 0;
    if (rendering_suspended) {
      return true;
    }
    presentation_changes_measured = true;
    if (!detail::MeasurePlatformEventCall(
            engine->config_.platform_event_diagnostic_threshold_ms,
            engine->platform_event_diagnostic_sequence_, "presentation_changes",
            engine->performance_stats_ ? &presentation_changes_ms : nullptr,
            [this] { return engine->ApplyPendingPresentationChanges(); })) {
      engine->shutdown_requested_ = true;
      return false;
    }
    max_frames = static_cast<uint32_t>(engine->command_buffers_.size());
    if (max_frames == 0) {
      LOG_ERROR("No command buffers are available after processing window events");
      return false;
    }
    if (engine->current_frame_ >= max_frames) {
      engine->current_frame_ = 0;
    }
    command_buffer = engine->command_buffers_[engine->current_frame_].get();
    if (!command_buffer) {
      LOG_ERROR("Current frame command buffer is unavailable");
      return false;
    }
    return true;
  }

  bool InputUpdate() {
    if (engine->input_system_) {
      engine->input_system_->Update();
    }
    return true;
  }

  bool FrameTiming() {
    const auto current_time = std::chrono::high_resolution_clock::now();
    delta_time =
        std::chrono::duration<float>(current_time - *last_time).count();
    *last_time = current_time;
    engine->elapsed_time_ += delta_time;
    cpu_frame_start = std::chrono::high_resolution_clock::now();
    return true;
  }

  bool BeginFrameStats() {
    if (engine->performance_stats_) {
      engine->performance_stats_->BeginFrame(delta_time);
    }
    return true;
  }

  bool AudioUpdate() {
    if (engine->audio_system_) {
      engine->audio_system_->Update();
    }
    return true;
  }

  void ReportFrameSlotStall(double fence_wait_ms, uint64_t target_value,
                            uint64_t completed_before) {
    ++engine->severe_frame_slot_stall_count_;
    const uint64_t completed_after =
        engine->frame_fence_->GetCompletedValue();
    const auto diagnostic_time =
        std::chrono::high_resolution_clock::now();
    double submission_age_ms = 0.0;
    if (engine->current_frame_ < engine->frame_submission_times_.size() &&
        engine->frame_submission_times_[engine->current_frame_]
                .time_since_epoch()
                .count() != 0) {
      submission_age_ms =
          std::chrono::duration<double, std::milli>(
              std::chrono::high_resolution_clock::now() -
              engine->frame_submission_times_[engine->current_frame_])
              .count();
    }
    constexpr auto kWarningInterval = std::chrono::seconds(5);
    if (engine->last_frame_slot_stall_warning_.time_since_epoch().count() ==
            0 ||
        diagnostic_time - engine->last_frame_slot_stall_warning_ >=
            kWarningInterval) {
      // Keep severe wait diagnostics available in optimized builds even
      // when compile-time filtering removes ordinary warning macros.
      spdlog::warn(
          "Frame-slot wait warning #{}: slot {} waited {:.2f} ms for "
          "fence {} (completed {} -> {}, submission age {:.2f} ms, "
          "slots={}); correlate with queue/presentation scheduling",
          engine->severe_frame_slot_stall_count_, engine->current_frame_,
          fence_wait_ms, target_value, completed_before, completed_after,
          submission_age_ms, engine->frame_fence_values_.size());
      engine->last_frame_slot_stall_warning_ = diagnostic_time;
    }
  }

  void OnFrameSlotReady(uint64_t target_value, uint64_t completed_before,
                        uint64_t trace_wait_begin,
                        uint64_t trace_wait_end) {
    if (engine->gpu_frame_trace_) {
      engine->gpu_frame_trace_->Collect(
          engine->current_frame_, target_value, completed_before,
          engine->frame_fence_->GetCompletedValue(), trace_wait_begin,
          trace_wait_end, *engine->graphics_queue_);
    }
    if (!engine->frame_captures_->Empty())
      engine->frame_captures_->Poll(engine->frame_fence_->GetCompletedValue());
    // Frame-local memory may only be recycled after the frame-slot fence has
    // proved that no in-flight GPU work can still reference it.
    if (engine->memory_system_) {
      engine->memory_system_->BeginFrame();
    }
    if (engine->renderer_) {
      engine->renderer_->ResetBindGroupPool(engine->current_frame_);
    }
    if (engine->render_assets_) {
      engine->render_assets_->PollShaderHotReload();
    }
  }

  bool WaitForFrameSlot() {
    const uint64_t target_value =
        engine->frame_fence_values_[engine->current_frame_];
    const uint64_t completed_before =
        engine->frame_fence_->GetCompletedValue();
    const auto trace_wait_begin = engine->gpu_frame_trace_
        ? detail::startup_trace_detail::ReadCounter() : 0;
    const auto fence_wait_start = std::chrono::high_resolution_clock::now();
    const bool fence_ready =
        engine->frame_fence_->Wait(target_value, UINT64_MAX);
    const auto trace_wait_end = engine->gpu_frame_trace_
        ? detail::startup_trace_detail::ReadCounter() : 0;
    const double fence_wait_ms =
        std::chrono::duration<double, std::milli>(
            std::chrono::high_resolution_clock::now() - fence_wait_start)
            .count();
    if (engine->performance_stats_) {
      engine->performance_stats_->RecordCpuScope(
          "frame_slot.fence_wait", "engine.frame_slot", 1,
          fence_wait_ms);
    }
    if (fence_wait_ms >= 100.0) {
      ReportFrameSlotStall(fence_wait_ms, target_value, completed_before);
    }
    if (!fence_ready) {
      LOG_ERROR("Failed to wait for frame slot {}", engine->current_frame_);
      return false;
    }
    OnFrameSlotReady(target_value, completed_before, trace_wait_begin,
                     trace_wait_end);
    return true;
  }


  bool AcquireSwapchainImage() {
    if (!engine->swapchain_->AcquireNextImage(&acquired_image)) {
      LOG_WARN("Failed to acquire swapchain image");
      return false;
    }
    *image_index = acquired_image.image_index;
    return true;
  }

  bool BeginCommandRecording() {
    command_buffer->Reset();
    if (!command_buffer->Begin()) {
      LOG_ERROR("Failed to begin command buffer");
      return false;
    }
    if (engine->gpu_frame_trace_)
      engine->gpu_frame_trace_->Begin(engine->current_frame_, *command_buffer);
    if (engine->swapchain_) {
      command_buffer->SetSwapchainDepthAttachment(engine->swapchain_.get());
    }
    return true;
  }

  bool ToolUI() {
    InputCaptureState capture_state;
    if (engine->tool_ui_backend_) {
      engine->tool_ui_backend_->BeginFrame();
      if (engine->performance_stats_ &&
          engine->performance_stats_->IsOverlayVisible()) {
        DrawPerformanceStatsUI(*engine->tool_ui_backend_,
                               engine->performance_stats_->GetSnapshot(),
                               &engine->localization_);
      }
      if (engine->application_) {
        engine->application_->OnToolUI(*engine, *engine->tool_ui_backend_);
      }
      engine->tool_ui_backend_->EndFrame();
      capture_state.keyboard = engine->tool_ui_backend_->WantsKeyboardCapture();
      capture_state.mouse = engine->tool_ui_backend_->WantsMouseCapture();
    }
    if (engine->overlay_renderer_) {
      capture_state.keyboard =
          capture_state.keyboard ||
          engine->overlay_renderer_->WantsKeyboardCapture();
      capture_state.mouse = capture_state.mouse ||
                            engine->overlay_renderer_->WantsPointerCapture();
    }
    if (engine->input_system_) {
      engine->input_system_->SetCaptureState(capture_state);
    }
    return true;
  }

  bool ApplicationUpdate() {
    if (engine->application_) {
      engine->application_->OnUpdate(*engine, delta_time);
    }
    return true;
  }

  bool Physics() {
    if (engine->world_) {
      engine->world_->AdvancePhysics(delta_time);
    }
    return true;
  }

  bool SceneUpdateAndExtraction() {
    engine->cascaded_shadows_ready_for_frame_ = false;
    if (engine->world_) {
      const uint32_t render_width =
          engine->renderer_ ? engine->renderer_->GetRenderWidth() : 0;
      const uint32_t render_height =
          engine->renderer_ ? engine->renderer_->GetRenderHeight() : 0;
      frame_data = &engine->world_->UpdateAndExtract({
          .delta_time = delta_time,
          .render_width = render_width,
          .render_height = render_height,
      });
      if (engine->cascaded_shadows_) {
        Camera *camera = engine->world_->GetScene()->GetActiveCamera();
        const bool shadows_active = engine->config_.enable_cascaded_shadows &&
                                    camera &&
                                    !frame_data->directional_lights.empty();
        if (shadows_active) {
          const Camera::Config &camera_config = camera->GetConfig();
          engine->cascaded_shadows_->Update(
              camera->GetViewMatrix(), camera_config.fov,
              camera_config.aspect_ratio, camera_config.near_plane,
              camera_config.far_plane,
              frame_data->directional_lights.front().direction,
              engine->current_frame_);
          engine->cascaded_shadows_ready_for_frame_ = true;
        } else {
          engine->cascaded_shadows_->UpdateDisabled(engine->current_frame_);
        }
        if (engine->cascaded_shadows_->HasCasterResources()) {
          frame_data->inactive_directional_shadow_map = INVALID_TEXTURE;
          frame_data->inactive_directional_shadow_data = INVALID_BUFFER;
          for (DrawCall &draw : frame_data->draws)
            engine->cascaded_shadows_->ApplyToParameters(&draw.material);
        } else {
          engine->cascaded_shadows_->SetInactiveBindings(*frame_data);
        }
      }
    }
    return true;
  }

  bool OverlayBuild() {
    if (engine->overlay_renderer_) {
      float dpi_scale = 1.0f;
      if (engine->window_) {
        const int content_width =
            std::max(1, engine->window_->GetContentWidth());
        const int content_height =
            std::max(1, engine->window_->GetContentHeight());
        const float scale_x = static_cast<float>(std::max(
                                  1u, engine->renderer_->GetRenderWidth())) /
                              static_cast<float>(content_width);
        const float scale_y = static_cast<float>(std::max(
                                  1u, engine->renderer_->GetRenderHeight())) /
                              static_cast<float>(content_height);
        dpi_scale = std::max(0.01f, (scale_x + scale_y) * 0.5f);
      }
      engine->overlay_renderer_->BeginFrame(
          std::max(1u, engine->renderer_->GetRenderWidth()),
          std::max(1u, engine->renderer_->GetRenderHeight()), dpi_scale,
          engine->current_frame_);
      if (engine->application_) {
        engine->application_->OnOverlayUI(
            *engine, engine->overlay_renderer_->GetUI(), *frame_data);
      }
      engine->overlay_renderer_->BuildRetainedOverlay(
          engine->input_system_.get(), delta_time);
      if (engine->window_) {
        std::optional<TextInputArea> native_text_input_area;
        if (const std::optional<UiTextInputArea> ui_area =
                engine->overlay_renderer_->GetUI()
                    .Retained()
                    .GetTextInputArea()) {
          const int x = static_cast<int>(std::floor(ui_area->rect.min.x));
          const int y = static_cast<int>(std::floor(ui_area->rect.min.y));
          const int right =
              static_cast<int>(std::ceil(ui_area->rect.max.x));
          const int bottom =
              static_cast<int>(std::ceil(ui_area->rect.max.y));
          native_text_input_area = TextInputArea{
              .x = x,
              .y = y,
              .width = std::max(1, right - x),
              .height = std::max(1, bottom - y),
              .cursor_offset = static_cast<int>(
                  std::lround(ui_area->cursor_offset)),
          };
        }
        const bool text_input_active = native_text_input_area.has_value();
        engine->window_->SetTextInputArea(
            std::move(native_text_input_area));
        engine->window_->SetTextInputActive(text_input_active);
      }
    }
    return true;
  }

  bool RenderGraphSetup() {
    if (engine->cascaded_shadows_) {
      if (engine->cascaded_shadows_ready_for_frame_) {
        engine->cascaded_shadows_->AddRenderGraphPasses(*render_graph,
                                                        *frame_data);
      } else {
        engine->cascaded_shadows_->AddInactiveDepthInitialization(
            *render_graph);
      }
    }
    if (engine->application_) {
      engine->application_->OnRenderGraph(*engine, *render_graph,
                                          *frame_data);
    }
    return true;
  }

  bool RenderFrame() {
    if (!engine->window_reveal_after_first_present_pending_ && engine->pending_still_photo_)
      engine->renderer_->PrepareStillPhoto(*engine->pending_still_photo_);
    if (!engine->renderer_->RenderFrame(command_buffer, *image_index,
                                        engine->current_frame_, *frame_data,
                                        render_graph)) {
      LOG_ERROR("Failed to render frame");
      return false;
    }
    if (detail::ResolveExternalCoverStaging(
            engine->window_reveal_after_first_present_pending_,
            engine->config_.window_first_present_reveal_mode ==
                FirstPresentRevealMode::ExternalOpaqueCover) &&
        engine->window_external_cover_visible_frame_pending_) {
      engine->window_external_cover_visible_frame_rendered_ = true;
    }
    return true;
  }

  bool EndCommandRecording() {
    if (!engine->window_reveal_after_first_present_pending_ &&
        engine->frame_captures_->Requested()) {
      synchronous_capture_fallback = engine->frame_captures_->Record([&](bool optical) {
        if (optical)
          return engine->renderer_->RecordStillPhotoReadback(*command_buffer);
        return command_buffer->RecordImageReadback(
            {.swapchain = engine->swapchain_.get(), .image_index = *image_index});
      });
      recorded_captures = true;
    }
    if (engine->gpu_frame_trace_)
      engine->gpu_frame_trace_->End(engine->current_frame_, *command_buffer);
    if (!command_buffer->End()) {
      LOG_ERROR("Failed to end command buffer");
      return false;
    }
    return true;
  }

  bool SubmitFrame() {
    if (engine->window_reveal_after_first_present_pending_) {
      if (engine->shutdown_requested_) {
        LOG_INFO("First-present staging canceled before frame submission");
        if (engine->window_ &&
            !engine->window_->CancelFirstPresentReveal()) {
          LOG_ERROR("Failed to cancel startup presentation before shutdown");
        }
        return false;
      }
      if (!engine->window_) {
        LOG_ERROR("Cannot prepare the first-present reveal because the owned "
                  "window is unavailable");
        engine->shutdown_requested_ = true;
        return false;
      }
      if (!engine->ApplyDeferredFirstPresentWindowState()) {
        engine->shutdown_requested_ = true;
        return false;
      }
      const int framebuffer_width = engine->window_->GetFramebufferWidth();
      const int framebuffer_height = engine->window_->GetFramebufferHeight();
      if (framebuffer_width > 0 && framebuffer_height > 0 &&
          (static_cast<uint32_t>(framebuffer_width) !=
               engine->renderer_->GetRenderWidth() ||
           static_cast<uint32_t>(framebuffer_height) !=
               engine->renderer_->GetRenderHeight())) {
        engine->QueueFramebufferResize(framebuffer_width,
                                       framebuffer_height);
      }
    }

    const uint64_t signal_value = engine->next_frame_fence_value_++;
    const auto trace_submit_begin = engine->gpu_frame_trace_
        ? detail::startup_trace_detail::ReadCounter() : 0;
    if (!engine->graphics_queue_->Submit({
            .command_buffers = {command_buffer},
            .signal_fences = {{engine->frame_fence_.get(), signal_value}},
            .present_token = acquired_image.present_token.get(),
      })) {
      LOG_ERROR("Failed to submit frame {}", engine->current_frame_);
      engine->shutdown_requested_ = true;
      return false;
    }
    engine->frame_fence_values_[engine->current_frame_] = signal_value;
    engine->frame_submission_times_[engine->current_frame_] =
        std::chrono::high_resolution_clock::now();
    if (engine->gpu_frame_trace_)
      engine->gpu_frame_trace_->Submitted(
          engine->current_frame_, signal_value, trace_submit_begin,
          detail::startup_trace_detail::ReadCounter());
    return true;
  }

  bool recorded_captures = false;
  bool synchronous_capture_fallback = false;

  bool CaptureScreenshot() {
    // Do not insert a second readback stall in the deliberately narrow
    // Submit->fence->Arm->Present startup transaction. Keep the request queued
    // for the first ordinary frame after reveal.
    acquired_image.allow_deferred_composition =
        !engine->window_reveal_after_first_present_pending_ &&
        !engine->first_frame_after_suspension_ && engine->screenshot_request_path_.empty() &&
        !synchronous_capture_fallback;
    if (engine->window_reveal_after_first_present_pending_) {
      return true;
    }
    if (recorded_captures) {
      const auto fence = engine->frame_fence_values_[engine->current_frame_];
      engine->frame_captures_->Submitted(fence, [&](bool optical, RHISwapchainCapture &out) {
        if (!engine->frame_fence_->Wait(fence, UINT64_MAX))
          return false;
        return optical ? engine->renderer_->ReadStillPhoto(out)
                       : engine->swapchain_->CaptureImage(*image_index, &out);
      });
      engine->pending_still_photo_.reset();
    }
    if (!engine->screenshot_request_path_.empty()) {
      const bool ready =
          engine->frame_fence_->Wait(engine->frame_fence_values_[engine->current_frame_], UINT64_MAX);
      RHISwapchainCapture capture;
      std::string write_error;
      const bool still = engine->pending_still_photo_.has_value();
      const bool read = ready && (still ? engine->renderer_->ReadStillPhoto(capture)
                                        : engine->swapchain_->CaptureImage(*image_index, &capture));
      const auto final_path = PathFromUtf8(engine->screenshot_request_path_);
      if (read && (still ? tooling::WriteScreenshotAtomically : tooling::WriteScreenshot)(
                      final_path, capture.width, capture.height, capture.rgba8, &write_error)) {
        LOG_INFO("Saved screenshot '{}'", engine->screenshot_request_path_);
      } else {
        LOG_ERROR("Failed to save screenshot '{}': {}", engine->screenshot_request_path_,
                  write_error.empty() ? "image capture failed" : write_error);
      }
      engine->screenshot_request_path_.clear();
      engine->pending_still_photo_.reset();
    }
    return true;
  }

  bool PrepareFirstPresentStaging(bool external_cover_mode) {
    const uint64_t submitted_frame_value =
        engine->frame_fence_values_[engine->current_frame_];
    if (!engine->frame_fence_ ||
        !engine->frame_fence_->Wait(submitted_frame_value, UINT64_MAX)) {
      LOG_ERROR("Failed to complete the submitted first frame before Present");
      if (engine->window_ &&
          !engine->window_->CancelFirstPresentReveal()) {
        LOG_ERROR("Failed to restore the startup cloak after fence failure");
      }
      engine->shutdown_requested_ = true;
      return false;
    }
    if (engine->shutdown_requested_) {
      LOG_INFO("First-present window reveal canceled by shutdown request");
      if (engine->window_ &&
          !engine->window_->CancelFirstPresentReveal()) {
        LOG_ERROR("Failed to cancel the startup reveal on shutdown");
      }
      return false;
    }
    if (external_cover_mode) {
      // External-cover staging arms the native show after a hidden warm-up
      // Present. This frame therefore begins only after Arm/show, and its
      // full render/submit/fence/Present is the image handed to the user.
      first_present_reveal_armed =
          detail::ResolveExternalCoverVisibleFrameReady(
              engine->window_external_cover_visible_frame_pending_,
              engine->window_external_cover_visible_frame_rendered_);
      if (engine->window_external_cover_visible_frame_pending_ &&
          !first_present_reveal_armed) {
        LOG_ERROR("External-cover handoff rejected a frame that was not "
                  "rendered after the native show was armed");
        if (engine->window_ &&
            !engine->window_->CancelFirstPresentReveal()) {
          LOG_ERROR("Failed to cancel an unrendered external-cover frame");
        }
        engine->shutdown_requested_ = true;
        return false;
      }
    } else {
      const FirstPresentRevealArmResult arm_result = engine->window_
          ? engine->window_->ArmFirstPresentReveal()
          : FirstPresentRevealArmResult::FatalFailure;
      if (arm_result != FirstPresentRevealArmResult::Succeeded) {
        LOG_ERROR("Failed to arm the window immediately before its first "
                  "Present");
        if (engine->window_ &&
            !engine->window_->CancelFirstPresentReveal()) {
          LOG_ERROR("Failed to restore the startup cloak after arm "
                    "failure");
        }
        engine->shutdown_requested_ = true;
        return false;
      }
      first_present_reveal_armed = true;
    }
    return true;
  }

  bool HandleExternalCoverArmForNextFrame() {
    if (!engine->first_present_handoff_callback_) {
      LOG_ERROR("External opaque-cover startup has no handoff callback");
      if (engine->window_ &&
          !engine->window_->CancelFirstPresentReveal()) {
        LOG_ERROR("Failed to cancel callback-less startup staging");
      }
      engine->shutdown_requested_ = true;
      return false;
    }
    const FirstPresentRevealArmResult arm_result = engine->window_
        ? engine->window_->ArmFirstPresentReveal()
        : FirstPresentRevealArmResult::FatalFailure;
    const auto arm_action =
        detail::ResolveExternalCoverArmSchedulingAction(arm_result);
    if (arm_action == detail::ExternalCoverArmSchedulingAction::
                          RetryAfterNextWarmupPresent) {
      engine->window_external_cover_visible_frame_pending_ = false;
      engine->window_external_cover_visible_frame_rendered_ = false;
      LOG_WARN("External-cover startup Arm failed after a verified native "
               "hide/flush/readback rollback; retrying after the next "
               "successful warm-up Present");
      detail::WriteStartupTrace(
          "engine.external_cover.arm_retry",
          "action=retry_after_next_warmup_present");
      return true;
    }
    if (arm_action ==
        detail::ExternalCoverArmSchedulingAction::Shutdown) {
      LOG_ERROR("Failed to show the startup window beneath its external "
                "opaque cover; native rollback was not verified");
      if (engine->window_ &&
          !engine->window_->CancelFirstPresentReveal()) {
        LOG_ERROR("Failed to cancel external-cover startup after arm "
                  "failure");
      }
      engine->shutdown_requested_ = true;
      return false;
    }
    engine->window_external_cover_visible_frame_pending_ = true;
    engine->window_external_cover_visible_frame_rendered_ = false;
    LOG_INFO("External-cover startup armed; waiting for a fresh visible "
             "render/submit/fence/Present before handoff");
    return true;
  }

  FirstPresentHandoffResult InvokeExternalCoverHandoff() {
    // Consume the member before invoking user code. The local copy keeps
    // its target alive if the callback reconfigures the Engine, while the
    // one-shot contract cannot leak a stale application capture into a
    // later Engine lifecycle.
    const auto handoff = engine->first_present_handoff_callback_;
    engine->first_present_handoff_callback_ = {};
    if (handoff) {
      return handoff(*engine->window_);
    }
    LOG_ERROR("External opaque-cover handoff callback was cleared "
              "after startup arm");
    return FirstPresentHandoffResult::Failed;
  }

  void HandleFailedExternalCoverHandoff(
      FirstPresentHandoffResult handoff_result) {
    const auto handoff_action =
        detail::ResolveExternalCoverHandoffAction(handoff_result);
    if (handoff_action == detail::ExternalCoverHandoffAction::
                              CancelMainAfterVerifiedCoverRestore) {
      LOG_ERROR("Application restored its external opaque cover after a "
                "failed handoff");
      if (engine->window_->CancelFirstPresentReveal()) {
        engine->window_reveal_after_first_present_pending_ = false;
      } else {
        LOG_ERROR("Failed to hide and flush the main window behind the "
                  "verified restored cover");
      }
    } else {
      // RevealAfterFirstPresent already committed the native staging
      // transaction. The callback could not verify a restored cover, so
      // an additional Cancel would manufacture a two-hidden-window gap.
      // Explicitly terminate the scheduling state as a failure while
      // leaving the last potentially visible main surface untouched.
      engine->window_reveal_after_first_present_pending_ = false;
      if (handoff_result == FirstPresentHandoffResult::MainPreserved) {
        LOG_ERROR("External opaque-cover handoff failed; the verified "
                  "main surface will remain published until shutdown");
      } else {
        LOG_ERROR("External opaque-cover handoff and recovery could not "
                  "be verified; preserving native visibility state until "
                  "shutdown");
      }
    }
    engine->window_external_cover_visible_frame_pending_ = false;
    engine->window_external_cover_visible_frame_rendered_ = false;
    engine->shutdown_requested_ = true;
  }

  bool RevealAfterFirstPresentHandoff(bool external_cover_mode) {
    if (!engine->window_->RevealAfterFirstPresent()) {
      LOG_ERROR("Failed to reveal the window after its first present");
      if (!engine->window_->CancelFirstPresentReveal()) {
        LOG_ERROR("Failed to cancel startup presentation after reveal "
                  "commit failed");
      }
      engine->shutdown_requested_ = true;
      return false;
    }
    FirstPresentHandoffResult handoff_result =
        FirstPresentHandoffResult::Completed;
    if (external_cover_mode) {
      handoff_result = InvokeExternalCoverHandoff();
    }
    detail::WriteStartupTrace(
        "engine.external_cover.handoff_result",
        std::string("result=") +
            FirstPresentHandoffResultName(handoff_result));
    const auto handoff_action =
        detail::ResolveExternalCoverHandoffAction(handoff_result);
    if (handoff_action !=
        detail::ExternalCoverHandoffAction::Complete) {
      HandleFailedExternalCoverHandoff(handoff_result);
      return false;
    }
    engine->window_reveal_after_first_present_pending_ =
        detail::ResolveWindowRevealPendingAfterAttempt(
            engine->window_reveal_after_first_present_pending_, true,
            true);
    engine->window_external_cover_visible_frame_pending_ = false;
    engine->window_external_cover_visible_frame_rendered_ = false;
    LOG_INFO("Window revealed after its first successful present");
    return true;
  }

  bool HandlePresentFailure(
      detail::ExternalCoverPresentAction external_cover_action,
      bool external_cover_mode) {
    LOG_WARN("Failed to present frame");
    if (!engine->swapchain_->IsValid()) {
      LOG_ERROR("Presentation failed and the swapchain is no longer valid");
      engine->shutdown_requested_ = true;
      return false;
    }
    if (external_cover_action ==
                detail::ExternalCoverPresentAction::RestageHidden ||
        (!external_cover_mode && first_present_reveal_armed)) {
      const bool canceled =
          engine->window_ && engine->window_->CancelFirstPresentReveal();
      const bool restaged = canceled &&
          engine->window_->PrepareFirstPresentReveal();
      engine->window_external_cover_visible_frame_pending_ = false;
      engine->window_external_cover_visible_frame_rendered_ = false;
      if (!restaged) {
        LOG_ERROR("Failed to restore the cloaked startup state after a "
                  "first-present failure");
        engine->shutdown_requested_ = true;
        return false;
      }
    }
    return true;
  }

  bool HandlePresentSuccess(
      bool pending_staged_resize,
      detail::ExternalCoverPresentAction external_cover_action,
      bool external_cover_mode) {
    engine->first_frame_after_suspension_ = false;
    if (pending_staged_resize) {
      LOG_INFO("First-present staging remains active until a frame at the "
               "deferred framebuffer extent is ready");
      return true;
    }
    if (external_cover_action ==
        detail::ExternalCoverPresentAction::ArmForNextFrame) {
      return HandleExternalCoverArmForNextFrame();
    }
    if (first_present_reveal_armed &&
        (!external_cover_mode ||
         external_cover_action ==
             detail::ExternalCoverPresentAction::Handoff)) {
      return RevealAfterFirstPresentHandoff(external_cover_mode);
    }
    return true;
  }

  bool PresentFrame() {
    const bool external_cover_mode = detail::ResolveExternalCoverStaging(
        engine->window_reveal_after_first_present_pending_,
        engine->config_.window_first_present_reveal_mode ==
            FirstPresentRevealMode::ExternalOpaqueCover);
    const bool pending_staged_resize =
        engine->window_reveal_after_first_present_pending_ &&
        engine->pending_framebuffer_resize_.load(
            std::memory_order_acquire) != 0;
    if (engine->window_reveal_after_first_present_pending_ &&
        !pending_staged_resize) {
      if (!PrepareFirstPresentStaging(external_cover_mode)) {
        return false;
      }
    }
    const bool present_succeeded =
        engine->swapchain_->Present(std::move(acquired_image));
    const auto external_cover_action = external_cover_mode
        ? detail::ResolveExternalCoverAfterPresent(
              engine->window_external_cover_visible_frame_pending_,
              present_succeeded)
        : detail::ExternalCoverPresentAction::KeepHidden;
    if (!present_succeeded) {
      return HandlePresentFailure(external_cover_action,
                                  external_cover_mode);
    }
    return HandlePresentSuccess(pending_staged_resize,
                                external_cover_action,
                                external_cover_mode);
  }

  bool EndFrameStats() {
    if (engine->performance_stats_) {
      // These intervals precede BeginFrameStats, so retain them in this
      // invocation until publishing instead of writing into its cleared list.
      engine->performance_stats_->RecordCpuScope(
          "platform.window_update", "engine.platform", 1, window_update_ms);
      if (presentation_changes_measured) {
        engine->performance_stats_->RecordCpuScope(
            "platform.presentation_changes", "engine.platform", 1,
            presentation_changes_ms);
      }
      for (const PhaseTiming &timing : phase_timings) {
        if (timing.phase == FramePhase::EndFrameStats ||
            timing.phase == FramePhase::AdvanceFrame) {
          continue;
        }
        engine->performance_stats_->RecordCpuScope(
            std::string(FramePhaseName(timing.phase)), "engine.frame_phase", 0,
            timing.cpu_time_ms);
      }
      if (engine->config_.performance_stats.enable_memory_snapshots &&
          engine->elapsed_time_ >=
              engine->next_performance_memory_sample_time_) {
        const auto memory_sample_start =
            std::chrono::high_resolution_clock::now();
        engine->performance_stats_->SetMemorySnapshots(
            engine->memory_system_ ? engine->memory_system_->GetSnapshot()
                                   : CPUMemorySnapshot{},
            engine->rhi_device_ ? engine->rhi_device_->GetMemorySnapshot()
                                : RHIMemorySnapshot{});
        const float interval = std::max(
            engine->config_.performance_stats.memory_snapshot_interval_seconds,
            0.1f);
        engine->next_performance_memory_sample_time_ =
            engine->elapsed_time_ + interval;
        const double memory_sample_ms =
            std::chrono::duration<double, std::milli>(
                std::chrono::high_resolution_clock::now() -
                memory_sample_start)
                .count();
        engine->performance_stats_->RecordCpuScope(
            "performance.memory_snapshot", "engine.performance", 1,
            memory_sample_ms);
      }
      const auto cpu_frame_end = std::chrono::high_resolution_clock::now();
      const float cpu_frame_time_ms = std::chrono::duration<float, std::milli>(
                                          cpu_frame_end - cpu_frame_start)
                                          .count();
      engine->performance_stats_->EndFrame(cpu_frame_time_ms);
    }
    return true;
  }

  bool AdvanceFrame() {
    engine->current_frame_ = (engine->current_frame_ + 1) % max_frames;
    return true;
  }
};

Engine::Engine() : frame_captures_(std::make_unique<tooling::FrameCaptureQueue>()) {}

Engine::~Engine() {
  Shutdown();

  LOG_INFO("Engine destroyed");
}

bool Engine::ValidateRevealConfiguration(
    const EngineConfig &config, EngineInitializationResult *failure) {
  const bool host_owns_window = config.external_macos_metal_layer != nullptr;
#if !defined(_WIN32)
  if (!host_owns_window &&
      config.window_first_present_reveal_mode ==
          FirstPresentRevealMode::ExternalOpaqueCover) {
    LOG_ERROR("External opaque-cover startup is supported only for "
              "engine-owned Windows windows");
    *failure = FailInitialization(
        EngineInitializationStage::Validation,
        "External opaque-cover startup is unsupported on this platform");
    return false;
  }
#endif
  if (!host_owns_window &&
      config.window_first_present_reveal_mode ==
          FirstPresentRevealMode::ExternalOpaqueCover) {
    if (!config.window_reveal_after_first_present ||
        config.window_transparent ||
        config.window_decorated ||
        config.window_mode != WindowMode::Windowed ||
        config.desktop_integration != DesktopIntegrationMode::Normal ||
        config.tray_icon.visible || config.window_always_on_top) {
      LOG_ERROR("External opaque-cover startup requires first-present "
                "reveal, an opaque undecorated windowed bootstrap, normal desktop "
                "integration, no startup tray icon, and a non-topmost main "
                "window");
      *failure = FailInitialization(
          EngineInitializationStage::Validation,
          "External opaque-cover startup configuration is invalid");
      return false;
    }
  }
  return true;
}

void Engine::PrepareInitialPresentationState(const EngineConfig &config) {
  const auto reveal_state = detail::ResolveWindowRevealStartup(
      config.window_initially_visible,
      config.window_reveal_after_first_present,
      config.external_macos_metal_layer != nullptr,
      kDeferWindowsShellIntegrationsForFirstPresent);
  window_reveal_after_first_present_pending_ =
      reveal_state.reveal_pending;
  window_external_cover_visible_frame_pending_ = false;
  window_external_cover_visible_frame_rendered_ = false;
  pending_framebuffer_resize_.store(0, std::memory_order_relaxed);
  transparent_presentation_state_ = {
      .capable = config.window_transparency_capable ||
                 config.window_transparent,
      .desired = config.window_transparent,
      .committed = config.window_transparent,
  };
}

bool Engine::InitializeSubsystems(
    const EngineConfig &config, EngineInitializationResult *failure) {
  if (!InitializeRuntimeServices(config)) {
    *failure = FailInitialization(EngineInitializationStage::RuntimeServices,
                                  "Failed to initialize runtime services");
    return false;
  }
  if (!InitializeWindow(config)) {
    *failure = FailInitialization(EngineInitializationStage::Window,
                                  "Failed to initialize the platform window");
    return false;
  }
  if (!InitializeGraphics(config)) {
    *failure = FailInitialization(EngineInitializationStage::Graphics,
                                  "Failed to initialize graphics services");
    return false;
  }
  if (!InitializeUserInterfaces(config)) {
    *failure = FailInitialization(EngineInitializationStage::UserInterfaces,
                                  "Failed to initialize user interfaces");
    return false;
  }
  if (!FinalizeInitialization()) {
    *failure = FailInitialization(EngineInitializationStage::Finalization,
                                  "Failed to finalize Engine initialization");
    return false;
  }
  return true;
}

EngineInitializationResult Engine::Initialize(const EngineConfig &config) {
  LOG_INFO("Engine Initialize()");

  if (state_ != EngineState::Created && state_ != EngineState::Stopped) {
    EngineInitializationResult result = {
        .success = false,
        .stage = EngineInitializationStage::Validation,
        .message = "Engine initialization requires Created or Stopped state",
    };
    LOG_ERROR("{}", result.message);
    return result;
  }

  state_ = EngineState::Initializing;

  config_ = config;
  EngineInitializationResult failure;
  if (!ValidateRevealConfiguration(config, &failure)) {
    return failure;
  }

  PrepareInitialPresentationState(config);
  if (!InitializeSubsystems(config, &failure)) {
    return failure;
  }

  state_ = EngineState::Ready;
  return {
      .success = true,
      .stage = EngineInitializationStage::None,
      .message = {},
  };
}

EngineInitializationResult
Engine::FailInitialization(EngineInitializationStage stage,
                           std::string message) {
  state_ = EngineState::Failed;
  EngineInitializationResult result = {
      .success = false,
      .stage = stage,
      .message = std::move(message),
  };
  LOG_ERROR("{}", result.message);
#if defined(__EMSCRIPTEN__)
  ReportWebFailure(result.message.c_str());
#endif
  if (window_reveal_after_first_present_pending_ && window_) {
    CancelPendingFirstPresentPresentation("initialization failure");
  }
  Shutdown();
  return result;
}

bool Engine::InitializeRuntimeEnvironment(const EngineConfig &config) {
  std::string runtime_path_error;
  std::optional<RuntimePaths> discovered_paths = RuntimePaths::Discover(
      config.application_name, config.runtime_path_overrides,
      &runtime_path_error);
  if (!discovered_paths) {
    LOG_ERROR("Failed to discover runtime paths: {}", runtime_path_error);
    return false;
  }
  runtime_paths_ = std::make_unique<RuntimePaths>(std::move(*discovered_paths));
  if (!runtime_paths_->EnsureWritableDirectories(&runtime_path_error)) {
    LOG_ERROR("Failed to initialize writable runtime paths: {}",
              runtime_path_error);
    runtime_paths_.reset();
    return false;
  }
  resource_locator_ = std::make_unique<ResourceLocator>(*runtime_paths_);
  LOG_INFO("Runtime root: {}", PathToUtf8(runtime_paths_->RuntimeRoot()));
  for ([[maybe_unused]] const ResourceMount &mount :
       resource_locator_->GetMounts()) {
    LOG_INFO("Resource mount {}:// -> {}", mount.scheme, PathToUtf8(mount.root));
  }
  SetFrameRateLimit(config.frame_rate_limit);
  return true;
}

bool Engine::ValidateGraphicsBackend(const EngineConfig &config) {
  const std::string backend_error =
      GetRHIBackendSupportError(config.graphics_backend);
  if (!backend_error.empty()) {
    LOG_ERROR("{}", backend_error);
    return false;
  }
  LOG_INFO("Requested RHI backend: {}",
           GetRHIBackendName(config.graphics_backend));
  return true;
}

bool Engine::InitializeCoreSystems(const EngineConfig &config) {
  RegisterPerformanceStatsUILocalization(&localization_);
  running_ = false;
  shutdown_requested_ = false;
  rendering_paused_ = false;
  display_off_suspended_ = false;
  first_frame_after_suspension_ = true;
  next_performance_memory_sample_time_ = 0.0f;
  event_bus_ = std::make_unique<EventBus>();
  memory_system_ = std::make_unique<MemorySystem>(config.memory);
  input_system_ = std::make_unique<InputSystem>(config.input);
  if (config.enable_audio) {
    audio_system_ = std::make_unique<AudioSystem>();
    if (!audio_system_->Initialize(config.audio, *resource_locator_)) {
      LOG_ERROR("Failed to initialize audio system");
      audio_system_.reset();
      return false;
    }
  }
  if (config.enable_performance_stats) {
    performance_stats_ =
        std::make_unique<PerformanceStats>(config.performance_stats);
  }
  world_ = std::make_unique<World>();
  if (!world_->Initialize({
          .enable_physics = config.enable_physics,
          .physics = config.physics,
      })) {
    LOG_ERROR("Failed to initialize runtime World");
    world_.reset();
    return false;
  }
  return true;
}

bool Engine::InitializeRuntimeServices(const EngineConfig &config) {
  if (!InitializeRuntimeEnvironment(config)) {
    return false;
  }
  if (!ValidateGraphicsBackend(config)) {
    return false;
  }
  return InitializeCoreSystems(config);
}

WindowConfig Engine::BuildWindowConfig(const EngineConfig &config) {
  const auto reveal_state = detail::ResolveWindowRevealStartup(
      config.window_initially_visible,
      config.window_reveal_after_first_present,
      config.external_macos_metal_layer != nullptr,
      kDeferWindowsShellIntegrationsForFirstPresent);
  WindowConfig window_config;
  window_config.title = config.window_title;
  window_config.width = config.window_width;
  window_config.height = config.window_height;
  window_config.visible = reveal_state.create_visible;
  window_config.first_present_reveal_mode = reveal_state.reveal_pending
      ? config.window_first_present_reveal_mode
      : FirstPresentRevealMode::PlatformDefault;
  window_config.resizable = true;
  window_config.mode = reveal_state.defer_window_mode
                           ? WindowMode::Windowed
                           : config.window_mode;
  const bool defer_initial_decoration =
      detail::ShouldDeferInitialWindowDecorationForAlphaComposition(
#if defined(_WIN32)
          config.graphics_backend == RHIBackend::D3D12,
#else
          false,
#endif
          config.window_transparency_capable || config.window_transparent,
          config.window_decorated);
  if (defer_initial_decoration) {
    window_config.visible = false;
  }
  window_config.decorated =
      defer_initial_decoration ? false : config.window_decorated;
  window_config.transparent = config.window_transparent;
  window_config.transparent_framebuffer =
      config.window_transparency_capable || config.window_transparent;
  window_config.always_on_top = config.window_always_on_top;
  window_config.mouse_passthrough = config.window_mouse_passthrough;
  window_config.activation_policy = config.window_activation_policy;
  window_config.desktop_integration = config.desktop_integration;
  window_config.tray_icon = config.tray_icon;
#if defined(_WIN32)
  if (reveal_state.defer_desktop_integration) {
    window_config.desktop_integration = DesktopIntegrationMode::Normal;
  }
  if (reveal_state.defer_tray_icon) {
    window_config.tray_icon.visible = false;
  }
#endif
  if (config.external_macos_metal_layer) {
    window_config.external_surface_type =
        WindowNativeHandleType::MacOSMetalLayer;
    window_config.external_surface = config.external_macos_metal_layer;
  }
  return window_config;
}

bool Engine::InitializeWindow(const EngineConfig &config) {
  WindowConfig window_config = BuildWindowConfig(config);
  window_ = CreatePlatformWindow(window_config);
  if (!window_) {
    LOG_ERROR("Failed to create platform window");
    return false;
  }

  if (!window_->Initialize()) {
    LOG_ERROR("Failed to initialize window");
    return false;
  }

  if (window_reveal_after_first_present_pending_ &&
      !window_->PrepareFirstPresentReveal()) {
    LOG_ERROR("Failed to prepare the owned window for first-present reveal");
    return false;
  }

  InstallWindowCallbacks();
  return true;
}

namespace {

template <typename Event>
void ForwardInputEvent(InputSystem *input_system, EventBus *event_bus,
                       const Event &event) {
  if (input_system) {
    input_system->ProcessEvent(event);
  }
  if (event_bus) {
    event_bus->Publish(event);
  }
}

}  // namespace

void Engine::InstallFrameWindowCallbacks() {
  window_->SetResizeCallback([this](int width, int height) {
    if (event_bus_) {
      event_bus_->Publish(WindowResizeEvent{
        .width = width,
        .height = height,
      });
    }
    LOG_INFO("Window resized: {}x{}", width, height);
    QueueFramebufferResize(width, height);
  });

  window_->SetCloseCallback([this]() {
    if (application_ && !application_->OnCloseRequest(*this)) {
      LOG_INFO("Window close canceled by application");
      return false;
    }
    shutdown_requested_ = true;
    if (event_bus_) {
      event_bus_->Publish(WindowCloseEvent{});
    }
    LOG_INFO("Window close requested");
    return true;
  });
}

void Engine::InstallInputForwardingCallbacks() {
  window_->SetKeyCallback([this](const KeyEvent &event) {
    ForwardInputEvent(input_system_.get(), event_bus_.get(), event);
  });
  window_->SetMouseButtonCallback([this](const MouseButtonEvent &event) {
    ForwardInputEvent(input_system_.get(), event_bus_.get(), event);
  });
  window_->SetMouseMoveCallback([this](const MouseMoveEvent &event) {
    ForwardInputEvent(input_system_.get(), event_bus_.get(), event);
  });
  window_->SetMouseScrollCallback([this](const MouseScrollEvent &event) {
    ForwardInputEvent(input_system_.get(), event_bus_.get(), event);
  });
  window_->SetTextInputCallback([this](const TextInputEvent &event) {
    ForwardInputEvent(input_system_.get(), event_bus_.get(), event);
  });
  window_->SetTextCompositionCallback(
      [this](const TextCompositionEvent &event) {
        ForwardInputEvent(input_system_.get(), event_bus_.get(), event);
      });
}

void Engine::InstallWindowCallbacks() {
  InstallFrameWindowCallbacks();
  InstallInputForwardingCallbacks();
}

bool Engine::ApplyDeferredFirstPresentWindowState() {
  if (!window_) {
    LOG_ERROR("Cannot apply deferred window state without an owned window");
    return false;
  }
  if (config_.window_mode != WindowMode::Windowed &&
      !window_->SetWindowMode(config_.window_mode)) {
    LOG_ERROR("Failed to enable deferred window mode before startup "
              "presentation");
    return false;
  }
#if defined(_WIN32)
  if (config_.desktop_integration != DesktopIntegrationMode::Normal &&
      !window_->SetDesktopIntegration(config_.desktop_integration)) {
    LOG_ERROR("Failed to enable deferred desktop integration before startup "
              "presentation");
    return false;
  }
  if (config_.tray_icon.visible &&
      !window_->SetTrayIcon(config_.tray_icon)) {
    LOG_ERROR("Failed to enable deferred tray icon before startup "
              "presentation");
    return false;
  }
#endif
  return true;
}

void Engine::CancelPendingFirstPresentPresentation(const char* context) {
  (void)context;
  if (config_.window_first_present_reveal_mode ==
      FirstPresentRevealMode::ExternalOpaqueCover) {
    first_present_handoff_callback_ = {};
  }
  if (!window_reveal_after_first_present_pending_ || !window_) return;
  if (!window_->CancelFirstPresentReveal()) {
    LOG_ERROR("Failed to cancel first-present staging during {}",
              context ? context : "unknown lifecycle transition");
    return;
  }
  window_reveal_after_first_present_pending_ = false;
  window_external_cover_visible_frame_pending_ = false;
  window_external_cover_visible_frame_rendered_ = false;
}

bool Engine::InitializeGraphicsDevice(const EngineConfig &config) {
  RHIDeviceConfig rhi_config;
  rhi_config.backend = config.graphics_backend;
  rhi_config.application_name = config.application_name.empty()
                                    ? config.window_title
                                    : config.application_name;
  rhi_config.application_version = 1;
  rhi_config.adapter_preference = config.graphics_adapter_preference;
  rhi_config.adapter_index = config.graphics_adapter_index;
  rhi_config.enable_debug_validation =
      config.enable_graphics_debug_validation;
  rhi_config.enable_queue_clock_calibration =
      config.enable_gpu_frame_trace && detail::IsStartupTraceEnabled();

  rhi_device_ = CreateRHIDevice(rhi_config);
  if (!rhi_device_) {
    LOG_ERROR("Failed to create RHI device for the selected backend");
    return false;
  }

  if (!rhi_device_->Initialize()) {
    LOG_ERROR("Failed to initialize RHI device");
    return false;
  }

  LOG_INFO("RHI device: {}", rhi_device_->GetDeviceName());
  // Keep the native event queue responsive during synchronous startup. This
  // also lets the dark startup client surface repaint before shader creation.
  if (!window_->Update()) {
    LOG_INFO("Window closed during RHI initialization");
    return false;
  }

  if (window_reveal_after_first_present_pending_) {
    LOG_INFO("Window reveal deferred until the first successful present");
  }
  if (performance_stats_) {
    performance_stats_->SetRHIBackendName(
        GetRHIBackendName(rhi_device_->GetBackend()));
  }
  return true;
}

bool Engine::InitializeSwapchain(const EngineConfig &config,
                                 SwapchainConfig *out_config) {
  // Initialize swapchain
  SwapchainConfig swapchain_config;
  swapchain_config.width =
      static_cast<uint32_t>(window_->GetFramebufferWidth());
  swapchain_config.height =
      static_cast<uint32_t>(window_->GetFramebufferHeight());
  swapchain_config.max_frames_in_flight = config.max_frames_in_flight;
  swapchain_config.allow_present_clipping =
      !detail::ResolveExternalCoverStaging(
          window_reveal_after_first_present_pending_,
          config.window_first_present_reveal_mode ==
              FirstPresentRevealMode::ExternalOpaqueCover);
  // Native alpha capability belongs to the window. The swapchain starts in
  // the requested active mode, so an opaque launch never accidentally selects
  // a compositor alpha path merely because transparency may be enabled later.
  swapchain_config.transparent = config.window_transparent;
  swapchain_config.presentation_policy = config.presentation_policy;

  swapchain_ = CreateRHISwapchain(config.graphics_backend);
  if (!swapchain_) {
    LOG_ERROR("Failed to create swapchain for the selected backend");
    return false;
  }

  const RHINativeSurface native_surface =
      ToRHINativeSurface(window_->GetNativeHandle());
  if (!native_surface.IsValid()) {
    LOG_ERROR("Window did not provide a valid native surface");
    return false;
  }

  if (!swapchain_->Initialize(rhi_device_.get(), native_surface,
                              swapchain_config)) {
    LOG_ERROR("Failed to initialize swapchain");
    return false;
  }
  const bool deferred_initial_decoration =
      detail::ShouldDeferInitialWindowDecorationForAlphaComposition(
#if defined(_WIN32)
          config.graphics_backend == RHIBackend::D3D12,
#else
          false,
#endif
          config.window_transparency_capable || config.window_transparent,
          config.window_decorated);
  if (deferred_initial_decoration &&
      (!window_->SetDecorated(true) || !window_->IsDecorated())) {
    LOG_ERROR("Failed to restore the requested window decoration after "
              "initializing alpha composition");
    return false;
  }
  if (deferred_initial_decoration &&
      !window_reveal_after_first_present_pending_ &&
      config.window_initially_visible &&
      (!window_->SetVisible(true) || !window_->IsVisible())) {
    LOG_ERROR("Failed to reveal the initially visible window after "
              "initializing alpha composition");
    return false;
  }
  *out_config = swapchain_config;
  return true;
}

bool Engine::InitializeGraphics(const EngineConfig &config) {
  if (!InitializeGraphicsDevice(config)) {
    return false;
  }

  SwapchainConfig swapchain_config;
  if (!InitializeSwapchain(config, &swapchain_config)) {
    return false;
  }

  // Initialize renderer
  auto renderer = std::make_unique<Renderer>();
  renderer_impl_ = renderer.get();
  renderer_ = std::move(renderer);
  if (!renderer_->Initialize(rhi_device_.get(), swapchain_.get(),
                             *resource_locator_)) {
    LOG_ERROR("Failed to initialize renderer");
    return false;
  }
  renderer_->SetPerformanceStats(performance_stats_.get());
  renderer_->SetRenderThreadingConfig(config_.render_threading);

  resource_manager_ =
      std::make_unique<ResourceManager>(rhi_device_.get(), *resource_locator_);
  render_assets_ = std::make_unique<RenderAssetManager>(resource_manager_.get(),
                                                        renderer_.get());
  render_assets_->SetShaderHotReloadConfig({
      .enabled = config_.enable_shader_hot_reload,
      .poll_interval =
          std::chrono::milliseconds(config_.shader_hot_reload_poll_interval_ms),
      .debounce =
          std::chrono::milliseconds(config_.shader_hot_reload_debounce_ms),
  });

  LOG_INFO("Renderer initialized successfully");
  if (!window_->Update()) {
    LOG_INFO("Window closed during renderer initialization");
    return false;
  }
  swapchain_config_ = swapchain_config;
  return true;
}

bool Engine::InitializeToolUiBackend(const EngineConfig &config) {
  const bool needs_performance_overlay = config_.enable_performance_stats &&
                                         config_.performance_stats.show_overlay;
  if (!config_.enable_tool_ui && !needs_performance_overlay) {
    return true;
  }
  tool_ui_backend_ = CreateToolUIBackend(config.graphics_backend);
  if (!tool_ui_backend_ || !tool_ui_backend_->Initialize(
                               window_.get(), rhi_device_.get(),
                               swapchain_.get(), config_.ui_font_paths)) {
    LOG_ERROR("Failed to initialize the ToolUI backend");
    return false;
  }
  tool_ui_backend_->SetPerformanceStats(performance_stats_.get());
  tool_ui_backend_->SetRenderer(renderer_.get());
  return true;
}

bool Engine::InitializeOverlayRenderer() {
  overlay_renderer_ = std::make_unique<OverlayRenderer>();
  if (!overlay_renderer_->Initialize(renderer_impl_, rhi_device_.get(),
                                     config_.ui_font_paths)) {
    LOG_ERROR("Failed to initialize the Runtime Overlay UI");
    return false;
  }
  overlay_renderer_->GetUI().Retained().SetClipboardCallbacks(
      [this]() {
        return window_ ? window_->GetClipboardText().value_or(std::string{})
                       : std::string{};
      },
      [this](std::string_view text) {
        if (window_) (void)window_->SetClipboardText(text);
      });
  return true;
}

void Engine::InstallUiLateRenderGraphCallback() {
  renderer_->SetLateRenderGraphCallback([this](RenderGraph &graph,
                                               const RenderFrameData &,
                                               uint32_t image_index) {
    if (overlay_renderer_ && overlay_renderer_->HasDrawCommands()) {
      overlay_renderer_->AddRenderGraphPass(graph, image_index);
    }
    if (tool_ui_backend_) {
      graph.AddPass(
          "Tool UI",
          [this](RenderGraphPassBuilder &builder) {
            for (TextureHandle texture :
                 tool_ui_backend_->GetFrameTextureReads()) {
              builder.ReadSampledTexture(texture);
            }
            builder.WriteBackbuffer(RenderGraphAttachmentOps::LoadStore());
          },
          [this, image_index](const RenderGraphContext &context) {
            const RenderGraphAttachmentOps color_ops =
                context.GetAttachmentOps(
                    RenderGraphResource::Backbuffer(),
                    RenderGraphTextureAccess::ColorAttachment,
                    RenderGraphAttachmentOps::LoadStore());
            return context.renderer->RenderBackbufferOverlayPass(
                context.command_buffer, image_index,
                [this](IRHICommandBuffer *command_buffer) {
                  tool_ui_backend_->Render(command_buffer);
                },
                color_ops);
          });
    }
  });
}

bool Engine::InitializeUserInterfaces(const EngineConfig &config) {
#if defined(__EMSCRIPTEN__)
  // Browsers cannot open desktop system fonts. Append the optional package
  // font after application-provided paths, retaining each UI's built-in fallback.
  config_.ui_font_paths.push_back(
      PathToUtf8(runtime_paths_->EngineResourceRoot() / "fonts" / "ui.ttf"));
#endif
  if (!InitializeToolUiBackend(config)) {
    return false;
  }
  if (config_.enable_overlay_ui && !InitializeOverlayRenderer()) {
    return false;
  }
  if (tool_ui_backend_ || overlay_renderer_) {
    InstallUiLateRenderGraphCallback();
  }
  return true;
}


bool Engine::FinalizeInitialization() {
  if (!world_ || !world_->IsInitialized()) {
    LOG_ERROR("Runtime World is not initialized");
    return false;
  }

  // Create synchronization objects
  if (!CreateSyncObjects()) {
    LOG_ERROR("Failed to create synchronization objects");
    return false;
  }
  if (!InitializeCascadedShadows(config_.enable_cascaded_shadows,
                                 config_.cascaded_shadows)) {
    return false;
  }
  if (!window_->Update()) {
    LOG_INFO("Window closed during final engine initialization");
    return false;
  }

  return true;
}

bool Engine::CreateSyncObjects() {
  uint32_t max_frames = swapchain_->GetImageCount();

  // Create command buffers
  command_buffers_.resize(max_frames);
  for (uint32_t i = 0; i < max_frames; ++i) {
    command_buffers_[i] = rhi_device_->CreateCommandBuffer();
    if (!command_buffers_[i]) {
      LOG_ERROR("Failed to create command buffer for frame {}", i);
      CleanupSyncObjects();
      return false;
    }
  }

  graphics_queue_ = rhi_device_->GetQueue(RHIQueueType::Graphics);
  frame_fence_ = rhi_device_->CreateTimelineFence(0);
  if (!graphics_queue_ || !frame_fence_) {
    LOG_ERROR("Failed to create graphics queue timeline synchronization");
    CleanupSyncObjects();
    return false;
  }
  frame_fence_values_.assign(max_frames, 0);
  frame_submission_times_.assign(max_frames, {});
  last_frame_slot_stall_warning_ = {};
  severe_frame_slot_stall_count_ = 0;
  next_frame_fence_value_ = 1;
  if (config_.enable_gpu_frame_trace && detail::IsStartupTraceEnabled()) {
    gpu_frame_trace_ = std::make_unique<detail::GpuFrameTrace>(
        *rhi_device_, max_frames, ++gpu_frame_trace_generation_);
  }
  if (config_.suspend_when_display_off) {
    spdlog::info("Session display-off sync-sequence-reset next_frame_fence={}",
                 next_frame_fence_value_);
  }

  current_frame_ = 0;
  LOG_INFO("Created {} frames in flight", max_frames);
  return true;
}

void Engine::CleanupSyncObjects() {
  gpu_frame_trace_.reset();
  frame_fence_.reset();
  frame_fence_values_.clear();
  frame_submission_times_.clear();
  last_frame_slot_stall_warning_ = {};
  severe_frame_slot_stall_count_ = 0;
  graphics_queue_ = nullptr;
  command_buffers_.clear();
}

void Engine::Run() { RunApplication(nullptr); }

void Engine::Run(Application &application) { RunApplication(&application); }

void Engine::Run(ApplicationCallbacks callbacks) {
  Application application(std::move(callbacks));
  RunApplication(&application);
}

void Engine::RunApplication(Application *application) {
  LOG_DEBUG("Engine Run()");
  if (state_ != EngineState::Ready && state_ != EngineState::Running) {
    LOG_ERROR("Engine Run() requires Ready or Running state");
    return;
  }
  if (running_ && application_ != application) {
    LOG_ERROR("Engine Run() cannot change Application while running");
    return;
  }
  // Tick owns application shutdown and releases the borrowed Application.
  // A request received between frames must still pass through that path.
#if defined(__EMSCRIPTEN__)
  RunWebFrameLoop(application);
#else
  RunPacedFrameLoop(application);
#endif
  LOG_INFO("Engine loop ended");
}

#if defined(__EMSCRIPTEN__)
void Engine::RunWebFrameLoop(Application *application) {
  double earliest_ms = 0.0;
  for (;;) {
    const double frame_ms = WaitForWebFrame(earliest_ms);
    if (!TickApplication(application)) {
      break;
    }
    const double limit = GetFrameRateLimit();
    earliest_ms = limit > 0.0 ? frame_ms + 1000.0 / limit : 0.0;
  }
}
#endif

#if !defined(__EMSCRIPTEN__)
void Engine::RunPacedFrameLoop(Application *application) {
#if defined(_WIN32)
  ScopedWindowsTimerResolution timer_resolution;
#endif
  for (;;) {
    const auto frame_start = std::chrono::high_resolution_clock::now();
    if (!TickApplication(application)) {
      break;
    }
    const double frame_rate_limit = GetFrameRateLimit();
    if (frame_rate_limit <= 0.0) {
#if defined(_WIN32)
      timer_resolution.Disable();
#endif
      continue;
    }
#if defined(_WIN32)
    // Windows commonly defaults to a roughly 15.6 ms scheduler tick. Request
    // 1 ms timing only while this Run invocation uses an explicit frame cap;
    // otherwise sleep_until can turn a 120 FPS target into about 64 FPS.
    timer_resolution.Enable();
#endif
    const auto frame_interval =
        std::chrono::duration<double>(1.0 / frame_rate_limit);
    const auto deadline =
        frame_start +
        std::chrono::duration_cast<
            std::chrono::high_resolution_clock::duration>(frame_interval);
#if defined(_WIN32)
    // Leave enough headroom for the 1 ms Windows scheduler quantum, then use
    // the short yield loop to land on the requested deadline.
    constexpr auto coarse_guard = std::chrono::microseconds(1500);
#else
    constexpr auto coarse_guard = std::chrono::microseconds(750);
#endif
    const auto coarse_deadline = deadline - coarse_guard;
    if (std::chrono::high_resolution_clock::now() < coarse_deadline) {
      std::this_thread::sleep_until(coarse_deadline);
    }
    while (std::chrono::high_resolution_clock::now() < deadline) {
      std::this_thread::yield();
    }
  }
}
#endif

void Engine::SetFrameRateLimit(double frames_per_second) {
  if (!std::isfinite(frames_per_second) || frames_per_second <= 0.0) {
    frames_per_second = 0.0;
  }
  frame_rate_limit_.store(frames_per_second, std::memory_order_relaxed);
}

double Engine::GetFrameRateLimit() const {
  return frame_rate_limit_.load(std::memory_order_relaxed);
}

bool Engine::Tick() { return TickApplication(nullptr); }

bool Engine::Tick(Application &application) {
  return TickApplication(&application);
}

void Engine::StopRunningApplication() {
  if (!running_) {
    return;
  }

  // GPU work submitted by the final frame must be complete before the
  // application releases renderer-owned resources in OnShutdown().
  if (renderer_) {
    renderer_->WaitIdle();
  }
  frame_captures_->AfterIdle(frame_fence_ ? frame_fence_->GetCompletedValue() : 0, true);
  pending_still_photo_.reset();
  running_ = false;
  if (state_ == EngineState::Running) {
    state_ = shutdown_requested_ ? EngineState::Stopping
                                 : EngineState::Ready;
  }
  Application* stopped_application = application_started_ ? application_ : nullptr;
  application_started_ = false;
  application_ = nullptr;
  // Release the borrowed callback before invoking user code. A reentrant
  // shutdown or an application-side failure must not dispatch it twice.
  if (stopped_application) {
    stopped_application->OnShutdown(*this);
  }
}

bool Engine::StartRunningApplication(Application *application) {
  application_ = application;
  running_ = true;
  state_ = EngineState::Running;
  elapsed_time_ = 0.0f;
  tick_last_time_ = std::chrono::high_resolution_clock::now();
  if (application_ && !application_started_) {
    application_started_ = true;
    application_->OnStart(*this);
    // Application startup may synchronously load assets and compile shaders.
    // Do not report that setup time as the first simulation-frame delta.
    tick_last_time_ = std::chrono::high_resolution_clock::now();
  }
  if (shutdown_requested_ || state_ == EngineState::Stopping) {
    CancelPendingFirstPresentPresentation("application startup shutdown");
    StopRunningApplication();
    return false;
  }
  return true;
}

bool Engine::TickHiddenWindow() {
  first_frame_after_suspension_ = true;
  if (!frame_captures_->Empty() && frame_fence_)
    frame_captures_->Poll(frame_fence_->GetCompletedValue());
  // A tray-hidden desktop companion must keep pumping shell messages, but it
  // should consume no simulation or rendering work until shown again.
  if (!detail::MeasurePlatformEventCall(
          config_.platform_event_diagnostic_threshold_ms,
          platform_event_diagnostic_sequence_, "window_update.hidden", nullptr,
          [this] { return window_->Update(); })) {
    shutdown_requested_ = true;
    StopRunningApplication();
    return false;
  }
  if (application_) {
    application_->OnSuspendedTick(*this);
  }
  if (shutdown_requested_) {
    StopRunningApplication();
    return false;
  }
  tick_last_time_ = std::chrono::high_resolution_clock::now();
#if !defined(__EMSCRIPTEN__)
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
  return true;
}

bool Engine::TickApplication(Application *application) {
  if (state_ != EngineState::Ready && state_ != EngineState::Running &&
      state_ != EngineState::Stopping) {
    LOG_ERROR("Engine Tick() requires Ready, Running, or Stopping state");
    return false;
  }
  if (running_ && application_ != application) {
    LOG_ERROR("Engine Tick() cannot change Application while running");
    return false;
  }
  if (shutdown_requested_ || state_ == EngineState::Stopping) {
    CancelPendingFirstPresentPresentation("early shutdown");
    StopRunningApplication();
    return false;
  }
  if (!running_) {
    if (!StartRunningApplication(application)) {
      return false;
    }
  }
  if (window_ && !window_->IsVisible() &&
      !window_reveal_after_first_present_pending_) {
    return TickHiddenWindow();
  }
  bool executed = false;
  {
    uint32_t image_index = 0;
    RenderGraph render_graph;
    FrameRunContext phase_context;
    phase_context.engine = this;
    phase_context.last_time = &tick_last_time_;
    phase_context.image_index = &image_index;
    phase_context.frame_data = &world_->GetRenderFrameData();
    phase_context.render_graph = &render_graph;
    executed = phase_context.Execute();
  }

  if (shutdown_requested_) {
    // Destroy frame-local graph data before application shutdown. OnShutdown()
    // is allowed to release the renderer resources referenced by that data.
    CancelPendingFirstPresentPresentation("frame shutdown");
    StopRunningApplication();
    return false;
  }
  if (!executed) {
    CancelPendingFirstPresentPresentation("frame execution failure");
    StopRunningApplication();
    state_ = EngineState::Failed;
#if defined(__EMSCRIPTEN__)
    ReportWebFailure("Engine frame failed. See the browser console for details.");
#endif
    return false;
  }
  return executed;
}

void Engine::RequestShutdown() {
  shutdown_requested_ = true;
  if (state_ == EngineState::Ready || state_ == EngineState::Running) {
    state_ = EngineState::Stopping;
  }
  CancelPendingFirstPresentPresentation("shutdown request");
  if (window_) {
    window_->RequestClose();
  }
}

bool Engine::SetWindowMode(WindowMode mode) {
  if (!window_ || !window_->SetWindowMode(mode)) {
    return false;
  }
  config_.window_mode = mode;
  return true;
}

WindowMode Engine::GetWindowMode() const {
  return window_ ? window_->GetWindowMode() : config_.window_mode;
}

bool Engine::SetFullscreen(bool fullscreen) {
  return SetWindowMode(fullscreen ? WindowMode::BorderlessFullscreen
                                  : WindowMode::Windowed);
}

bool Engine::IsFullscreen() const {
  return GetWindowMode() == WindowMode::BorderlessFullscreen;
}

TransparentPresentationRequestResult
Engine::RequestTransparentPresentation(bool enabled) {
  const detail::TransparentPresentationRequestDecision decision =
      detail::QueueTransparentPresentation(
          transparent_presentation_state_, enabled);
  transparent_presentation_state_ = decision.state;
  return decision.result;
}

void Engine::QueueFramebufferResize(int width, int height) {
  uint64_t packed_extent = 0;
  if (width > 0 && height > 0) {
    packed_extent =
        (static_cast<uint64_t>(static_cast<uint32_t>(width)) << 32u) |
        static_cast<uint32_t>(height);
  }
  pending_framebuffer_resize_.store(packed_extent, std::memory_order_release);
}

bool Engine::RefreshSwapchainDependents() {
  CleanupSyncObjects();
  if (!CreateSyncObjects()) {
    LOG_ERROR("Failed to recreate frame synchronization after swapchain "
              "reconfiguration");
    return false;
  }
  if (!InitializeCascadedShadows(config_.enable_cascaded_shadows,
                                 config_.cascaded_shadows)) {
    LOG_ERROR("Failed to recreate cascaded shadows after swapchain "
              "reconfiguration");
    return false;
  }
  if (tool_ui_backend_) {
    tool_ui_backend_->OnSwapchainRecreated(swapchain_.get());
  }
  return true;
}

bool Engine::RollbackRejectedTransparency(uint64_t packed_extent,
                                          uint64_t transparency_generation) {
  if (!swapchain_->Reconfigure(swapchain_config_)) {
    LOG_ERROR("Swapchain rollback failed after the window rejected its "
              "transparency commit");
    return false;
  }
  if (!window_->SetTransparent(
          transparent_presentation_state_.committed) ||
      window_->IsTransparent() !=
          transparent_presentation_state_.committed) {
    LOG_ERROR("Native window transparency could not be restored after a "
              "rejected commit");
    return false;
  }
  if (!RefreshSwapchainDependents()) {
    return false;
  }
  transparent_presentation_state_ =
      detail::ResolveTransparentPresentation(
          transparent_presentation_state_, transparency_generation, false);
  if (packed_extent != 0) {
    pending_framebuffer_resize_.store(
        packed_extent, std::memory_order_release);
  }
  return true;
}

bool Engine::HandleSwapchainReconfigureFailure(
    uint64_t packed_extent, uint64_t transparency_generation, uint32_t width,
    uint32_t height) {
  const bool transparency_pending =
      transparent_presentation_state_.transition ==
      TransparentPresentationTransitionResult::Pending;
  if (detail::ClassifySwapchainReconfigureFailure(
          swapchain_->IsValid()) ==
      detail::SwapchainReconfigureFailureDisposition::FatalSwapchainLoss) {
    LOG_ERROR("Swapchain reconfiguration failed and the previous native "
              "swapchain could not be restored");
    return false;
  }
  if (!RefreshSwapchainDependents()) {
    return false;
  }
  if (!transparency_pending) {
    LOG_ERROR("Failed to recreate swapchain on resize to {}x{}", width,
              height);
    return false;
  }
  transparent_presentation_state_ =
      detail::ResolveTransparentPresentation(
          transparent_presentation_state_, transparency_generation, false);
  if (packed_extent != 0) {
    // The failed alpha transaction did not commit the resize either. Keep
    // the independent extent request for the following frame.
    pending_framebuffer_resize_.store(
        packed_extent, std::memory_order_release);
  }
  LOG_ERROR("Transparent presentation generation {} was rejected; the "
            "previous native swapchain was restored and remains committed",
            transparency_generation);
  return true;
}

bool Engine::ApplyPendingPresentationChanges() {
  const uint64_t packed_extent =
      pending_framebuffer_resize_.exchange(0, std::memory_order_acq_rel);
  const bool transparency_pending =
      transparent_presentation_state_.transition ==
      TransparentPresentationTransitionResult::Pending;
  if (packed_extent == 0 && !transparency_pending) {
    return true;
  }

  const uint32_t width = packed_extent != 0
      ? static_cast<uint32_t>(packed_extent >> 32u)
      : swapchain_config_.width;
  const uint32_t height = packed_extent != 0
      ? static_cast<uint32_t>(packed_extent)
      : swapchain_config_.height;
  if (!renderer_ || !swapchain_) {
    return true;
  }

  const uint64_t transparency_generation =
      transparent_presentation_state_.requested_generation;
  SwapchainConfig requested_config = swapchain_config_;
  requested_config.width = width;
  requested_config.height = height;
  requested_config.transparent = transparency_pending
      ? transparent_presentation_state_.desired
      : transparent_presentation_state_.committed;

  // Resize callbacks and application transparency requests are both deferred
  // to this pre-acquire boundary. One transaction handles both changes, so no
  // frame-local image or present token can outlive the replacement.
  renderer_->WaitIdle();
  frame_captures_->AfterIdle(frame_fence_ ? frame_fence_->GetCompletedValue() : 0, false);
  if (!swapchain_->Reconfigure(requested_config)) {
    return HandleSwapchainReconfigureFailure(packed_extent,
                                             transparency_generation, width,
                                             height);
  }

  if (transparency_pending && window_ &&
      (!window_->SetTransparent(requested_config.transparent) ||
       window_->IsTransparent() != requested_config.transparent)) {
    LOG_ERROR("Native window rejected transparent presentation generation {}; "
              "rolling the swapchain back",
              transparency_generation);
    return RollbackRejectedTransparency(
        packed_extent, transparency_generation);
  }
  swapchain_config_ = requested_config;
  if (transparency_pending) {
    transparent_presentation_state_ =
        detail::ResolveTransparentPresentation(
            transparent_presentation_state_, transparency_generation, true);
  }

  if (!RefreshSwapchainDependents()) return false;
  LOG_INFO("Swapchain reconfigured: {}x{}, transparent={}", width, height,
           swapchain_config_.transparent);
  return true;
}

bool Engine::RequestStillPhoto(std::string path, const StillPhotoSettings &settings) {
  if (path.empty() || !settings.IsValid())
    return false;
  RequestScreenshot(std::move(path));
  if (renderer_ && world_ && renderer_->SupportsStillPhoto(world_->GetRenderFrameData()))
    pending_still_photo_ = settings;
  else
    LOG_INFO("Still photo using the displayed frame because optical capture is unavailable");
  return true;
}

void Engine::RequestScreenshot(std::string output_path) {
  frame_captures_->RejectRequests();
  pending_still_photo_.reset();
  screenshot_request_path_ = std::move(output_path);
}

uint64_t Engine::RequestFrameCapture(std::string path,
                                     std::optional<StillPhotoSettings> optics) {
  if (!running_ || shutdown_requested_ || !screenshot_request_path_.empty() ||
      path.empty() || (optics && !optics->IsValid()))
    return 0;
  if (optics && (!renderer_ || !world_ ||
                 !renderer_->SupportsStillPhoto(world_->GetRenderFrameData())))
    optics.reset();
  const auto ticket = frame_captures_->Request(std::move(path), optics.has_value());
  if (ticket && optics)
    pending_still_photo_ = *optics;
  return ticket;
}

FrameCaptureStatus Engine::GetFrameCaptureStatus(uint64_t ticket) const {
  return frame_captures_->Status(ticket);
}

bool Engine::InitializeCascadedShadows(bool enabled,
                                       const CascadedShadowConfig &config) {
  if (!renderer_ || !rhi_device_ || command_buffers_.empty())
    return false;
  renderer_->WaitIdle();
  auto replacement = std::make_unique<CascadedShadowMap>();
  if (enabled) {
    if (!replacement->Initialize(
            rhi_device_.get(), renderer_.get(),
            "engine://shaders/csm_depth.vert.slang", config,
            GetFramesInFlight(),
            "engine://shaders/csm_instanced_depth.vert.slang",
            "engine://shaders/csm_masked_depth.vert.slang",
            "engine://shaders/csm_masked_instanced_depth.vert.slang",
            "engine://shaders/csm_masked_depth.frag.slang"))
      return false;
  } else if (!replacement->InitializeDisabled(rhi_device_.get(),
                                              renderer_.get())) {
    return false;
  }
  cascaded_shadows_ = std::move(replacement);
  return true;
}

bool Engine::SetCascadedShadowsEnabled(bool enabled) {
  if (renderer_ && enabled) {
    if (!cascaded_shadows_ || !cascaded_shadows_->HasCasterResources() ||
        cascaded_shadows_->GetConfig().resolution !=
            config_.cascaded_shadows.resolution) {
      if (!InitializeCascadedShadows(true, config_.cascaded_shadows))
        return false;
    } else {
      cascaded_shadows_->GetConfig() = config_.cascaded_shadows;
    }
  }
  config_.enable_cascaded_shadows = enabled;
  return true;
}

bool Engine::AreCascadedShadowsEnabled() const {
  return config_.enable_cascaded_shadows;
}

bool Engine::SetCascadedShadowConfig(const CascadedShadowConfig &config) {
  if (renderer_ && config_.enable_cascaded_shadows) {
    if (!cascaded_shadows_ ||
        config.resolution != cascaded_shadows_->GetConfig().resolution) {
      if (!InitializeCascadedShadows(true, config))
        return false;
    } else {
      cascaded_shadows_->GetConfig() = config;
    }
  }
  config_.cascaded_shadows = config;
  return true;
}

const CascadedShadowConfig &Engine::GetCascadedShadowConfig() const {
  return config_.cascaded_shadows;
}

void Engine::SetPhysicsPaused(bool paused) {
  if (world_) {
    world_->SetPhysicsPaused(paused);
  }
}

void Engine::StepPhysicsOnce() {
  if (world_) {
    world_->StepPhysicsOnce();
  }
}

bool Engine::IsSupportedModelPath(const std::string &path,
                                  std::string *error) const {
  const std::filesystem::path source_path = PathFromUtf8(path);
  std::string extension = PathToUtf8(source_path.extension());
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (extension == ".gltf" || extension == ".glb" || extension == ".fbx") {
    return true;
  }
  if (error) {
    *error = "Unsupported model format '" + extension +
             "' for '" + path + "' (supported: .gltf, .glb, .fbx)";
  }
  return false;
}

ShaderHandle Engine::ResolveModelShader(const ModelLoadOptions &options,
                                        const std::string &path,
                                        std::string *error) const {
  ShaderHandle shader = options.material_shader;
  if (shader == INVALID_SHADER) {
    shader = render_assets_->LoadShader("engine://shaders/pbr.leshader");
  }
  if (shader == INVALID_SHADER && error) {
    *error = "Failed to load the default model PBR shader for '" + path +
             "': " + render_assets_->GetLastShaderError();
  }
  return shader;
}

bool Engine::InstantiateModelAsset(Scene *target_scene,
                                   const std::string &path,
                                   const ModelLoadOptions &options,
                                   ModelLoadResult *result) {
  const ModelResourceHandle resource = resource_manager_->LoadModel(path);
  if (!resource.IsValid()) {
    result->error = resource_manager_->GetLastError();
    return false;
  }
  result->resource = resource;

  const ShaderHandle shader = ResolveModelShader(options, path, &result->error);
  if (shader == INVALID_SHADER) {
    return false;
  }

  ModelInstantiationOptions instance_options;
  instance_options.shader = shader;
  instance_options.mesh_cache_prefix = path;
  instance_options.bind_material_textures = options.load_textures;
  ModelInstantiationResult instance = render_assets_->InstantiateModel(
      target_scene, resource, instance_options);
  result->root = instance.GetRoot();
  if (!result->root.IsValid()) {
    result->error = "Failed to instantiate model '" + path + "'";
    return false;
  }
  return true;
}

bool Engine::ConfigureModelRoot(Scene *target_scene,
                                const ModelLoadOptions &options,
                                const std::string &path,
                                ModelLoadResult *result) {
  SceneNode *root = target_scene->GetNode(result->root);
  if (!root) {
    result->root = {};
    result->error = "Model root became invalid while loading '" + path + "'";
    return false;
  }
  if (!options.name.empty()) {
    root->SetName(options.name);
  }
  if (!root->GetTransform().SetLocalMatrix(options.local_transform)) {
    target_scene->RemoveNode(result->root);
    result->root = {};
    result->error = "Invalid model root transform for '" + path + "'";
    return false;
  }
  if (options.parent.IsValid()) {
    SceneNode *parent = target_scene->GetNode(options.parent);
    if (!parent) {
      target_scene->RemoveNode(result->root);
      result->root = {};
      result->error = "Invalid parent node while loading model '" + path + "'";
      return false;
    }
    parent->AddChild(root);
  }
  return true;
}

ModelLoadResult
Engine::LoadModel(const std::string &path, const ModelLoadOptions &options) {
  ModelLoadResult result;
  Scene *target_scene = options.scene ? options.scene : GetScene();
  if (!target_scene || !resource_manager_ || !render_assets_) {
    result.error = "Cannot load model before Engine initialization";
    return result;
  }

  if (!IsSupportedModelPath(path, &result.error)) {
    return result;
  }

  if (!InstantiateModelAsset(target_scene, path, options, &result)) {
    return result;
  }
  ConfigureModelRoot(target_scene, options, path, &result);
  return result;
}

bool Engine::LoadEnvironmentMap(const std::string &path,
                                uint32_t cube_face_size, float intensity,
                                bool create_skybox, SceneNode **out_skybox) {
  if (out_skybox) {
    *out_skybox = nullptr;
  }
  Scene *scene = GetScene();
  if (!render_assets_ || !scene) {
    LOG_ERROR("Cannot load environment map before engine initialization");
    return false;
  }

  EnvironmentTextureHandles handles =
      render_assets_->LoadEnvironmentMap(path, cube_face_size);
  if (!handles.IsValid()) {
    LOG_WARN("Failed to load environment map: {}", path);
    return false;
  }

  RenderEnvironment environment = scene->GetEnvironment();
  environment.skybox = handles.skybox;
  environment.irradiance = handles.irradiance;
  environment.prefiltered = handles.prefiltered;
  environment.brdf_lut = handles.brdf_lut;
  environment.intensity = intensity;
  scene->SetEnvironment(environment);

  if (!create_skybox) {
    return true;
  }

  SceneNode *skybox = CreateSkybox(handles.skybox, intensity);
  if (out_skybox) {
    *out_skybox = skybox;
  }
  if (!skybox) {
    LOG_WARN("Environment map was applied, but skybox creation failed");
  }
  return true;
}

SceneNode *Engine::CreateSkybox(TextureHandle skybox, float intensity,
                                const std::string &name) {
  Scene *scene = GetScene();
  if (!scene || !render_assets_ || skybox == INVALID_TEXTURE) {
    LOG_ERROR("Cannot create skybox: missing scene, render assets, or "
              "texture");
    return nullptr;
  }

  const ShaderHandle skybox_shader =
      render_assets_->LoadShader("engine://shaders/skybox.leshader");
  if (skybox_shader == INVALID_SHADER) {
    LOG_ERROR("Failed to create skybox shader");
    return nullptr;
  }

  MeshData skybox_mesh;
  skybox_mesh.vertices.resize(3);
  skybox_mesh.vertices[0].position = Vec3(-1.0f, -1.0f, 0.0f);
  skybox_mesh.vertices[1].position = Vec3(3.0f, -1.0f, 0.0f);
  skybox_mesh.vertices[2].position = Vec3(-1.0f, 3.0f, 0.0f);
  const MeshHandle skybox_mesh_handle =
      render_assets_->UploadMeshData(skybox_mesh, "engine:skybox_triangle");
  if (skybox_mesh_handle == INVALID_MESH) {
    LOG_ERROR("Failed to upload skybox mesh");
    return nullptr;
  }

  auto skybox_node = scene->CreateNodeForSetup(name);
  MeshRenderer *skybox_renderer = skybox_node->AddComponent<MeshRenderer>();
  skybox_renderer->SetFrustumCullingEnabled(false);
  skybox_renderer->SetMesh(skybox_mesh_handle);

  Material skybox_material;
  skybox_material.SetShader(skybox_shader);
  skybox_material.SetTexture(leisure::ParameterId::Literal("gSkyboxMap"),
                             skybox);
  skybox_material.SetFloat(leisure::ParameterId::Literal("skyboxIntensity"),
                           intensity);
  RenderState &skybox_state = skybox_material.GetRenderState();
  skybox_state.render_queue = RenderQueue::Skybox;
  skybox_state.cull_mode = CullMode::None;
  skybox_state.depth_compare_op = DepthCompareOp::LessOrEqual;
  skybox_state.depth_write_enable = false;
  const MaterialHandle skybox_material_handle =
      render_assets_->CreateMaterialHandle(skybox_material);
  if (skybox_material_handle == INVALID_MATERIAL) {
    LOG_ERROR("Failed to create skybox material resource");
    scene->RemoveNode(skybox_node->GetHandle());
    return nullptr;
  }
  skybox_renderer->SetMaterialHandle(skybox_material_handle);

  return skybox_node;
}

void Engine::DrainGpuAndStopApplication() {
  CancelPendingFirstPresentPresentation("engine shutdown");

  // Application shutdown may destroy renderer-owned resources. Complete all
  // submitted work before handing resource ownership back to the application.
  if (rhi_device_) {
    rhi_device_->WaitIdle();
  }
  frame_captures_->AfterIdle(frame_fence_ ? frame_fence_->GetCompletedValue() : 0, true);
  pending_still_photo_.reset();
  Application* stopped_application = application_started_ ? application_ : nullptr;
  application_started_ = false;
  application_ = nullptr;
  if (stopped_application) {
    stopped_application->OnShutdown(*this);
  }
}

void Engine::ShutdownFrontendServices() {
  if (renderer_) {
    renderer_->SetLateRenderGraphCallback(nullptr);
    renderer_->SetOverlayCallback(nullptr);
    renderer_->SetPerformanceStats(nullptr);
  }
  cascaded_shadows_.reset();
  if (overlay_renderer_) {
    overlay_renderer_->Cleanup();
    overlay_renderer_.reset();
  }
  if (tool_ui_backend_) {
    tool_ui_backend_->SetPerformanceStats(nullptr);
    tool_ui_backend_->Shutdown();
    tool_ui_backend_.reset();
  }

  if (audio_system_) {
    audio_system_->Shutdown();
    audio_system_.reset();
  }
  performance_stats_.reset();
}

void Engine::ShutdownContentAndRenderer() {
  // 2. Destroy simulation state before renderer-facing asset registries.
  if (world_) {
    world_->Shutdown();
    world_.reset();
  }

  render_assets_.reset();
  resource_manager_.reset();

  // 3. Cleanup renderer resources (shaders, meshes, pipelines, etc.)
  if (renderer_) {
    renderer_->Cleanup();
    renderer_.reset();
    renderer_impl_ = nullptr;
  }
  resource_locator_.reset();
  runtime_paths_.reset();
}

void Engine::ShutdownGraphicsDevices() {
  // 4. Cleanup synchronization objects (semaphores, fences)
  CleanupSyncObjects();

  // 5. Destroy swapchain
  swapchain_.reset();

  // 6. Destroy RHI device
  if (rhi_device_) {
    rhi_device_.reset();
  }

  // 7. Destroy window
  window_.reset();
}

void Engine::Shutdown() {
  if (state_ == EngineState::Stopped) {
    return;
  }
  LOG_INFO("Engine Shutdown()");
  state_ = EngineState::Stopping;
  shutdown_requested_ = true;
  running_ = false;
  DrainGpuAndStopApplication();
  ShutdownFrontendServices();
  ShutdownContentAndRenderer();
  ShutdownGraphicsDevices();
  input_system_.reset();
  event_bus_.reset();
  // Keep the allocator alive until every possible engine allocation owner has
  // been destroyed. This also makes future subsystem migration safe by
  // construction.
  memory_system_.reset();

  state_ = EngineState::Stopped;
  LOG_INFO("Engine shutdown complete");
}

ToolUI *Engine::GetToolUI() const { return tool_ui_backend_.get(); }

OverlayUI *Engine::GetOverlayUI() const {
  return overlay_renderer_ ? &overlay_renderer_->GetUI() : nullptr;
}

InputCaptureState Engine::GetInputCaptureState() const {
  return input_system_ ? input_system_->GetCaptureState() : InputCaptureState{};
}

bool Engine::IsKeyboardInputCaptured() const {
  return input_system_ && input_system_->IsKeyboardCaptured();
}

bool Engine::IsMouseInputCaptured() const {
  return input_system_ && input_system_->IsMouseCaptured();
}
} // namespace leisure
