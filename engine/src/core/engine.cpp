#include "leisure/core/engine.h"
#include "leisure/core/application.h"
#include "leisure/events/application_events.h"
#include "leisure/core/render_asset_manager.h"
#include "leisure/core/resource_manager.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/ui/performance_stats_ui.h"
#include "core/frame_scheduler.h"
#include "ui/overlay_renderer.h"
#include "ui/tool_ui_backend.h"
#include "render/cascaded_shadow_map.h"
#include <leisure/core/logger.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace leisure {
    namespace {
        void WriteLE16(std::ofstream& output, uint16_t value) {
            const char bytes[2] = {
                static_cast<char>(value & 0xff),
                static_cast<char>((value >> 8) & 0xff),
            };
            output.write(bytes, sizeof(bytes));
        }

        void WriteLE32(std::ofstream& output, uint32_t value) {
            const char bytes[4] = {
                static_cast<char>(value & 0xff),
                static_cast<char>((value >> 8) & 0xff),
                static_cast<char>((value >> 16) & 0xff),
                static_cast<char>((value >> 24) & 0xff),
            };
            output.write(bytes, sizeof(bytes));
        }

        bool SaveRGBA8AsBMP(const std::string& path,
                            const RHISwapchainCapture& capture) {
            if (path.empty() || capture.width == 0 || capture.height == 0 ||
                capture.rgba8.size() !=
                    static_cast<size_t>(capture.width) * capture.height * 4) {
                return false;
            }

            std::error_code error;
            const std::filesystem::path output_path(path);
            if (output_path.has_parent_path()) {
                std::filesystem::create_directories(
                    output_path.parent_path(), error);
                if (error) {
                    LOG_ERROR("Failed to create screenshot directory '{}': {}",
                              output_path.parent_path().string(),
                              error.message());
                    return false;
                }
            }

            std::ofstream output(path, std::ios::binary);
            if (!output) {
                LOG_ERROR("Failed to open screenshot file '{}'", path);
                return false;
            }

            const uint32_t row_bytes = capture.width * 4;
            const uint32_t image_bytes = row_bytes * capture.height;
            const uint32_t file_header_bytes = 14;
            const uint32_t dib_header_bytes = 40;
            const uint32_t pixel_offset =
                file_header_bytes + dib_header_bytes;
            const uint32_t file_bytes = pixel_offset + image_bytes;

            output.put('B');
            output.put('M');
            WriteLE32(output, file_bytes);
            WriteLE16(output, 0);
            WriteLE16(output, 0);
            WriteLE32(output, pixel_offset);

            WriteLE32(output, dib_header_bytes);
            WriteLE32(output, capture.width);
            WriteLE32(output, capture.height);
            WriteLE16(output, 1);
            WriteLE16(output, 32);
            WriteLE32(output, 0);
            WriteLE32(output, image_bytes);
            WriteLE32(output, 2835);
            WriteLE32(output, 2835);
            WriteLE32(output, 0);
            WriteLE32(output, 0);

            std::vector<uint8_t> row(row_bytes);
            for (uint32_t y = 0; y < capture.height; ++y) {
                const uint32_t src_y = capture.height - 1u - y;
                const size_t src_offset =
                    static_cast<size_t>(src_y) * row_bytes;
                for (uint32_t x = 0; x < capture.width; ++x) {
                    const size_t src = src_offset +
                        static_cast<size_t>(x) * 4;
                    const size_t dst = static_cast<size_t>(x) * 4;
                    row[dst + 0] = capture.rgba8[src + 2];
                    row[dst + 1] = capture.rgba8[src + 1];
                    row[dst + 2] = capture.rgba8[src + 0];
                    row[dst + 3] = 255;
                }
                output.write(reinterpret_cast<const char*>(row.data()),
                             row.size());
            }

            return output.good();
        }

        RHINativeSurface ToRHINativeSurface(
            const WindowNativeHandle& window_handle) {
            RHINativeSurface surface;
            surface.handle = window_handle.handle;
            switch (window_handle.type) {
                case WindowNativeHandleType::GLFW:
                    surface.type = RHINativeSurfaceType::GLFW;
                    break;
                case WindowNativeHandleType::Unknown:
                default:
                    surface.type = RHINativeSurfaceType::Unknown;
                    break;
            }
            return surface;
        }

    }  // namespace

    struct Engine::FrameRunContext {
        struct PhaseTiming {
            FramePhase phase = FramePhase::ToolUI;
            double cpu_time_ms = 0.0;
        };

        Engine* engine = nullptr;
        std::chrono::high_resolution_clock::time_point* last_time = nullptr;
        float delta_time = 0.0f;
        uint32_t max_frames = 0;
        uint32_t* image_index = nullptr;
        IRHICommandBuffer* command_buffer = nullptr;
        std::chrono::high_resolution_clock::time_point cpu_frame_start;
        RenderFrameData* frame_data = nullptr;
        RenderGraph* render_graph = nullptr;
        std::vector<PhaseTiming> phase_timings;

        bool Execute() {
            const FrameScheduler frame_scheduler;
            const std::array<FramePhaseStep, 23> frame_steps = {
                FramePhaseStep{FramePhase::InputBeginFrame,
                               &FrameRunContext::InputBeginFrameCallback,
                               this},
                FramePhaseStep{FramePhase::PlatformEvents,
                               &FrameRunContext::PlatformEventsCallback,
                               this, false},
                FramePhaseStep{FramePhase::FrameTiming,
                               &FrameRunContext::FrameTimingCallback, this},
                FramePhaseStep{FramePhase::BeginFrameStats,
                               &FrameRunContext::BeginFrameStatsCallback,
                               this},
                FramePhaseStep{FramePhase::AudioUpdate,
                               &FrameRunContext::AudioUpdateCallback, this},
                FramePhaseStep{FramePhase::WaitForFrameSlot,
                               &FrameRunContext::WaitForFrameSlotCallback,
                               this},
                FramePhaseStep{FramePhase::AcquireSwapchainImage,
                               &FrameRunContext::AcquireSwapchainImageCallback,
                               this},
                FramePhaseStep{FramePhase::BeginCommandRecording,
                               &FrameRunContext::BeginCommandRecordingCallback,
                               this},
                FramePhaseStep{FramePhase::ToolUI,
                               &FrameRunContext::ToolUICallback, this},
                FramePhaseStep{FramePhase::InputUpdate,
                               &FrameRunContext::InputUpdateCallback, this},
                FramePhaseStep{FramePhase::ApplicationUpdate,
                               &FrameRunContext::ApplicationUpdateCallback,
                               this},
                FramePhaseStep{FramePhase::UserUpdate,
                               &FrameRunContext::UserUpdateCallback, this},
                FramePhaseStep{FramePhase::Physics,
                               &FrameRunContext::PhysicsCallback, this},
                FramePhaseStep{
                    FramePhase::SceneUpdateAndExtraction,
                    &FrameRunContext::SceneUpdateAndExtractionCallback, this},
                FramePhaseStep{FramePhase::OverlayBuild,
                               &FrameRunContext::OverlayBuildCallback, this},
                FramePhaseStep{FramePhase::RenderGraphSetup,
                               &FrameRunContext::RenderGraphSetupCallback,
                               this},
                FramePhaseStep{FramePhase::RenderFrame,
                               &FrameRunContext::RenderFrameCallback, this},
                FramePhaseStep{FramePhase::EndCommandRecording,
                               &FrameRunContext::EndCommandRecordingCallback,
                               this},
                FramePhaseStep{FramePhase::SubmitFrame,
                               &FrameRunContext::SubmitFrameCallback, this},
                FramePhaseStep{FramePhase::CaptureScreenshot,
                               &FrameRunContext::CaptureScreenshotCallback,
                               this},
                FramePhaseStep{FramePhase::PresentFrame,
                               &FrameRunContext::PresentFrameCallback, this},
                FramePhaseStep{FramePhase::EndFrameStats,
                               &FrameRunContext::EndFrameStatsCallback, this},
                FramePhaseStep{FramePhase::AdvanceFrame,
                               &FrameRunContext::AdvanceFrameCallback, this},
            };
            if (!engine->performance_stats_) {
                return frame_scheduler.Execute(frame_steps);
            }
            phase_timings.clear();
            phase_timings.reserve(frame_steps.size());
            return frame_scheduler.Execute(
                frame_steps,
                FramePhaseProfileSink{
                    .record = &FrameRunContext::RecordPhaseProfile,
                    .context = this,
                });
        }

        static FrameRunContext& From(void* user_data) {
            return *static_cast<FrameRunContext*>(user_data);
        }

        static void RecordPhaseProfile(
            FramePhase phase, double cpu_time_ms, void* user_data) {
            From(user_data).phase_timings.push_back(PhaseTiming{
                .phase = phase,
                .cpu_time_ms = cpu_time_ms,
            });
        }

        static bool InputBeginFrameCallback(void* user_data) {
            return From(user_data).InputBeginFrame();
        }

        static bool PlatformEventsCallback(void* user_data) {
            return From(user_data).PlatformEvents();
        }

        static bool InputUpdateCallback(void* user_data) {
            return From(user_data).InputUpdate();
        }

        static bool FrameTimingCallback(void* user_data) {
            return From(user_data).FrameTiming();
        }

        static bool BeginFrameStatsCallback(void* user_data) {
            return From(user_data).BeginFrameStats();
        }

        static bool AudioUpdateCallback(void* user_data) {
            return From(user_data).AudioUpdate();
        }

        static bool WaitForFrameSlotCallback(void* user_data) {
            return From(user_data).WaitForFrameSlot();
        }

        static bool AcquireSwapchainImageCallback(void* user_data) {
            return From(user_data).AcquireSwapchainImage();
        }

        static bool BeginCommandRecordingCallback(void* user_data) {
            return From(user_data).BeginCommandRecording();
        }

        static bool ToolUICallback(void* user_data) {
            return From(user_data).ToolUI();
        }

        static bool ApplicationUpdateCallback(void* user_data) {
            return From(user_data).ApplicationUpdate();
        }

        static bool UserUpdateCallback(void* user_data) {
            return From(user_data).UserUpdate();
        }

        static bool PhysicsCallback(void* user_data) {
            return From(user_data).Physics();
        }

        static bool SceneUpdateAndExtractionCallback(void* user_data) {
            return From(user_data).SceneUpdateAndExtraction();
        }

        static bool OverlayBuildCallback(void* user_data) {
            return From(user_data).OverlayBuild();
        }

        static bool RenderGraphSetupCallback(void* user_data) {
            return From(user_data).RenderGraphSetup();
        }

        static bool RenderFrameCallback(void* user_data) {
            return From(user_data).RenderFrame();
        }

        static bool EndCommandRecordingCallback(void* user_data) {
            return From(user_data).EndCommandRecording();
        }

        static bool SubmitFrameCallback(void* user_data) {
            return From(user_data).SubmitFrame();
        }

        static bool CaptureScreenshotCallback(void* user_data) {
            return From(user_data).CaptureScreenshot();
        }

        static bool PresentFrameCallback(void* user_data) {
            return From(user_data).PresentFrame();
        }

        static bool EndFrameStatsCallback(void* user_data) {
            return From(user_data).EndFrameStats();
        }

        static bool AdvanceFrameCallback(void* user_data) {
            return From(user_data).AdvanceFrame();
        }

        bool InputBeginFrame() {
            if (engine->input_system_) {
                engine->input_system_->BeginFrame();
            }
            return true;
        }

        bool PlatformEvents() {
            if (!engine->window_->Update()) {
                engine->shutdown_requested_ = true;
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
            const auto current_time =
                std::chrono::high_resolution_clock::now();
            delta_time =
                std::chrono::duration<float>(current_time - *last_time)
                    .count();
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

        bool WaitForFrameSlot() {
            engine->in_flight_fences_[engine->current_frame_]->Wait(
                UINT64_MAX);
            if (engine->renderer_) {
                engine->renderer_->ResetBindGroupPool(
                    engine->current_frame_);
            }
            if (engine->render_assets_) {
                engine->render_assets_->PollShaderHotReload();
            }
            return true;
        }

        bool AcquireSwapchainImage() {
            if (!engine->swapchain_->AcquireNextImage(
                    *image_index,
                    engine->image_available_semaphores_[
                        engine->current_frame_].get(),
                    nullptr)) {
                LOG_WARN("Failed to acquire swapchain image");
                return false;
            }
            return true;
        }

        bool BeginCommandRecording() {
            engine->in_flight_fences_[engine->current_frame_]->Reset();
            command_buffer->Reset();
            if (!command_buffer->Begin()) {
                LOG_ERROR("Failed to begin command buffer");
                return false;
            }
            if (engine->swapchain_) {
                command_buffer->SetSwapchainDepthAttachment(
                    engine->swapchain_.get());
            }
            return true;
        }

        bool ToolUI() {
            InputCaptureState capture_state;
                if (engine->tool_ui_backend_) {
                    engine->tool_ui_backend_->BeginFrame();
                if (engine->performance_stats_ &&
                    engine->performance_stats_->IsOverlayVisible()) {
                    DrawPerformanceStatsUI(
                        *engine->tool_ui_backend_,
                        engine->performance_stats_->GetSnapshot(),
                        &engine->localization_);
                }
                if (engine->tool_ui_callback_) {
                    engine->tool_ui_callback_(*engine->tool_ui_backend_);
                }
                engine->tool_ui_backend_->EndFrame();
                capture_state.keyboard =
                    engine->tool_ui_backend_->WantsKeyboardCapture();
                capture_state.mouse =
                    engine->tool_ui_backend_->WantsMouseCapture();
            }
            if (engine->overlay_renderer_) {
                capture_state.keyboard = capture_state.keyboard ||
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

        bool UserUpdate() {
            if (engine->update_callback_) {
                engine->update_callback_(delta_time);
            }
            return true;
        }

        bool Physics() {
            if (engine->physics_world_) {
                FrameFixedStepPolicy policy;
                policy.fixed_time_step =
                    engine->config_.physics.fixed_time_step;
                policy.max_steps_per_frame =
                    engine->config_.physics.max_sub_steps;

                FrameFixedStepState fixed_step_state{
                    engine->physics_fixed_step_accumulator_};
                const FrameFixedStepPlan plan = PlanFixedSteps(
                    &fixed_step_state,
                    FrameFixedStepPlanRequest{
                        .delta_time = delta_time,
                        .manual_step_requests =
                            engine->physics_step_requests_,
                        .automatic_enabled = !engine->physics_paused_,
                        .policy = policy,
                    });
                engine->physics_fixed_step_accumulator_ =
                    fixed_step_state.accumulator;
                engine->physics_step_requests_ =
                    plan.remaining_manual_step_requests;
                for (uint32_t step = 0; step < plan.step_count; ++step) {
                    engine->physics_world_->Step(plan.fixed_delta_time);
                }
            }
            return true;
        }

        bool SceneUpdateAndExtraction() {
            engine->cascaded_shadows_ready_for_frame_ = false;
            if (engine->scene_) {
                engine->scene_->Update(delta_time);
                if (engine->renderer_) {
                    engine->scene_->UpdateActiveCameraRenderView(
                        engine->renderer_->GetRenderWidth(),
                        engine->renderer_->GetRenderHeight(),
                        engine->elapsed_time_);
                }
                engine->scene_->BuildRenderFrameData(frame_data);
                if (engine->cascaded_shadows_) {
                    Camera* camera = engine->scene_->GetActiveCamera();
                    const bool shadows_active =
                        engine->config_.enable_cascaded_shadows && camera &&
                        !frame_data->directional_lights.empty();
                    if (shadows_active) {
                        const Camera::Config& camera_config =
                            camera->GetConfig();
                        engine->cascaded_shadows_->Update(
                            camera->GetViewMatrix(), camera_config.fov,
                            camera_config.aspect_ratio,
                            camera_config.near_plane,
                            camera_config.far_plane,
                            frame_data->directional_lights.front().direction,
                            engine->current_frame_);
                        engine->cascaded_shadows_ready_for_frame_ = true;
                    } else {
                        engine->cascaded_shadows_->UpdateDisabled(
                            engine->current_frame_);
                    }
                    for (DrawCall& draw : frame_data->draws) {
                        engine->cascaded_shadows_->ApplyToMaterial(
                            &draw.material);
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
                    const float scale_x =
                        static_cast<float>(std::max(
                            1u, engine->renderer_->GetRenderWidth())) /
                        static_cast<float>(content_width);
                    const float scale_y =
                        static_cast<float>(std::max(
                            1u, engine->renderer_->GetRenderHeight())) /
                        static_cast<float>(content_height);
                    dpi_scale = std::max(
                        0.01f, (scale_x + scale_y) * 0.5f);
                }
                engine->overlay_renderer_->BeginFrame(
                    std::max(1u, engine->renderer_->GetRenderWidth()),
                    std::max(1u, engine->renderer_->GetRenderHeight()),
                    dpi_scale);
                if (engine->overlay_ui_callback_) {
                    engine->overlay_ui_callback_(
                        engine->overlay_renderer_->GetUI(), *frame_data);
                }
                engine->overlay_renderer_->BuildRetainedOverlay(
                    engine->input_system_.get(), delta_time);
            }
            return true;
        }

        bool RenderGraphSetup() {
            if (engine->cascaded_shadows_ &&
                engine->config_.enable_cascaded_shadows &&
                engine->cascaded_shadows_ready_for_frame_) {
                engine->cascaded_shadows_->AddRenderGraphPasses(
                    *render_graph, *frame_data);
            }
            if (engine->pre_render_callback_) {
                render_graph->AddPass(
                    "Legacy Pre-Render",
                    nullptr,
                    [engine_ptr = engine,
                     command_buffer_ptr = command_buffer,
                     frame_data_ptr = frame_data](
                        const RenderGraphContext&) {
                        engine_ptr->pre_render_callback_(
                            command_buffer_ptr, *frame_data_ptr);
                        return true;
                    });
            }
            if (engine->render_graph_callback_) {
                engine->render_graph_callback_(*render_graph, *frame_data);
            }
            return true;
        }

        bool RenderFrame() {
            if (!engine->renderer_->RenderFrame(
                    command_buffer, *image_index, engine->current_frame_,
                    *frame_data, render_graph)) {
                LOG_ERROR("Failed to render frame");
                return false;
            }
            return true;
        }

        bool EndCommandRecording() {
            if (!command_buffer->End()) {
                LOG_ERROR("Failed to end command buffer");
                return false;
            }
            return true;
        }

        bool SubmitFrame() {
            command_buffer->Submit(
                engine->image_available_semaphores_[
                    engine->current_frame_].get(),
                engine->render_finished_semaphores_[
                    engine->current_frame_].get(),
                engine->in_flight_fences_[engine->current_frame_].get());
            return true;
        }

        bool CaptureScreenshot() {
            if (!engine->screenshot_request_path_.empty()) {
                engine->in_flight_fences_[engine->current_frame_]->Wait(
                    UINT64_MAX);
                RHISwapchainCapture capture;
                if (engine->swapchain_->CaptureImage(
                        *image_index, &capture) &&
                    SaveRGBA8AsBMP(engine->screenshot_request_path_,
                                   capture)) {
                    LOG_INFO("Saved screenshot '{}'",
                             engine->screenshot_request_path_);
                } else {
                    LOG_ERROR("Failed to save screenshot '{}'",
                              engine->screenshot_request_path_);
                }
                engine->screenshot_request_path_.clear();
            }
            return true;
        }

        bool PresentFrame() {
            if (!engine->swapchain_->Present(
                    *image_index,
                    engine->render_finished_semaphores_[
                        engine->current_frame_].get())) {
                LOG_WARN("Failed to present frame");
            }
            return true;
        }

        bool EndFrameStats() {
            if (engine->performance_stats_) {
                for (const PhaseTiming& timing : phase_timings) {
                    if (timing.phase == FramePhase::EndFrameStats ||
                        timing.phase == FramePhase::AdvanceFrame) {
                        continue;
                    }
                    engine->performance_stats_->RecordCpuScope(
                        std::string(FramePhaseName(timing.phase)),
                        "engine.frame_phase", 0, timing.cpu_time_ms);
                }
                const auto cpu_frame_end =
                    std::chrono::high_resolution_clock::now();
                const float cpu_frame_time_ms =
                    std::chrono::duration<float, std::milli>(
                        cpu_frame_end - cpu_frame_start).count();
                engine->performance_stats_->EndFrame(cpu_frame_time_ms);
            }
            return true;
        }

        bool AdvanceFrame() {
            engine->current_frame_ =
                (engine->current_frame_ + 1) % max_frames;
            return true;
        }
    };

    Engine::Engine() {
    }

    Engine::~Engine() {
        Shutdown();
        
        LOG_INFO("Engine destroyed");
    }

    bool Engine::Initialize(const EngineConfig& config) {
        LOG_INFO("Engine Initialize()");

        config_ = config;
        std::string runtime_path_error;
        std::optional<RuntimePaths> discovered_paths = RuntimePaths::Discover(
            config.application_name, config.runtime_path_overrides,
            &runtime_path_error);
        if (!discovered_paths) {
            LOG_ERROR("Failed to discover runtime paths: {}",
                      runtime_path_error);
            return false;
        }
        runtime_paths_ = std::make_unique<RuntimePaths>(
            std::move(*discovered_paths));
        if (!runtime_paths_->EnsureWritableDirectories(&runtime_path_error)) {
            LOG_ERROR("Failed to initialize writable runtime paths: {}",
                      runtime_path_error);
            runtime_paths_.reset();
            return false;
        }
        resource_locator_ =
            std::make_unique<ResourceLocator>(*runtime_paths_);
        LOG_INFO("Runtime root: {}", runtime_paths_->RuntimeRoot().string());
        for (const ResourceMount& mount : resource_locator_->GetMounts()) {
            LOG_INFO("Resource mount {}:// -> {}", mount.scheme,
                     mount.root.string());
        }
        target_fps_.store(config.target_fps, std::memory_order_relaxed);
        const std::string backend_error =
            GetRHIBackendSupportError(config.graphics_backend);
        if (!backend_error.empty()) {
            LOG_ERROR("{}", backend_error);
            return false;
        }
        LOG_INFO("Requested RHI backend: {}",
                 GetRHIBackendName(config.graphics_backend));

        RegisterPerformanceStatsUILocalization(&localization_);
        running_ = false;
        shutdown_requested_ = false;
        physics_paused_ = false;
        physics_step_requests_ = 0;
        physics_fixed_step_accumulator_ = 0.0f;
        event_bus_ = std::make_unique<EventBus>();
        input_system_ = std::make_unique<InputSystem>(config.input);
        if (config.enable_audio) {
            audio_system_ = std::make_unique<AudioSystem>();
            if (!audio_system_->Initialize(config.audio,
                                           *resource_locator_)) {
                LOG_ERROR("Failed to initialize audio system");
                audio_system_.reset();
                return false;
            }
        }
        if (config.enable_performance_stats) {
            performance_stats_ =
                std::make_unique<PerformanceStats>(config.performance_stats);
        }
        if (config.enable_physics) {
            physics_world_ = std::make_unique<PhysicsWorld>();
            if (!physics_world_->Initialize(config.physics)) {
                LOG_ERROR("Failed to initialize physics world");
                physics_world_.reset();
                return false;
            }
        }

        WindowConfig window_config;
        window_config.title = config.window_title;
        window_config.width = config.window_width;
        window_config.height = config.window_height;
        window_config.resizable = true;
        window_config.vsync = config.vsync;

        window_ = CreateWindow(window_config);
        if (!window_) {
            LOG_ERROR("Failed to create platform window");
            return false;
        }
        
        if (!window_->Initialize()) {
            LOG_ERROR("Failed to initialize window");
            return false;
        }

        window_->SetResizeCallback([this](int width, int height) {
            if (event_bus_) {
                event_bus_->Publish(WindowResizeEvent{
                    .width = width,
                    .height = height,
                });
            }
            LOG_INFO("Window resized: {}x{}", width, height);
            if (width > 0 && height > 0 && swapchain_) {
                // Wait for GPU before recreating swapchain
                renderer_->WaitIdle();
                
                // Recreate swapchain with new dimensions
                if (swapchain_->Recreate(static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
                    LOG_INFO("Swapchain recreated: {}x{}", width, height);
                    
                    // Recreate sync objects to match new image count
                    CleanupSyncObjects();
                    if (!CreateSyncObjects()) {
                        LOG_ERROR("Failed to recreate sync objects after resize");
                    } else if (config_.enable_cascaded_shadows &&
                               !InitializeCascadedShadows()) {
                        LOG_ERROR(
                            "Failed to recreate cascaded shadows after resize");
                    }
                    if (tool_ui_backend_) {
                        tool_ui_backend_->OnSwapchainRecreated(swapchain_.get());
                    }
                } else {
                    LOG_ERROR("Failed to recreate swapchain on resize");
                }
            }
        });

        window_->SetCloseCallback([this]() {
            if (close_request_callback_ && !close_request_callback_()) {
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
        window_->SetKeyCallback([this](const KeyEvent& event) {
            if (input_system_) input_system_->ProcessEvent(event);
            if (event_bus_) event_bus_->Publish(event);
        });
        window_->SetMouseButtonCallback(
            [this](const MouseButtonEvent& event) {
                if (input_system_) input_system_->ProcessEvent(event);
                if (event_bus_) event_bus_->Publish(event);
            });
        window_->SetMouseMoveCallback([this](const MouseMoveEvent& event) {
            if (input_system_) input_system_->ProcessEvent(event);
            if (event_bus_) event_bus_->Publish(event);
        });
        window_->SetMouseScrollCallback(
            [this](const MouseScrollEvent& event) {
                if (input_system_) input_system_->ProcessEvent(event);
                if (event_bus_) event_bus_->Publish(event);
            });
        window_->SetTextInputCallback(
            [this](const TextInputEvent& event) {
                if (input_system_) input_system_->ProcessEvent(event);
                if (event_bus_) event_bus_->Publish(event);
            });

        RHIDeviceConfig rhi_config;
        rhi_config.backend = config.graphics_backend;
        rhi_config.application_name = config.application_name.empty() ?
            config.window_title : config.application_name;
        rhi_config.application_version = 1;
        rhi_config.validation_layers = true;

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
        if (performance_stats_) {
            performance_stats_->SetRHIBackendName(
                GetRHIBackendName(rhi_device_->GetBackend()));
        }

        // Initialize swapchain
        SwapchainConfig swapchain_config;
        swapchain_config.width =
            static_cast<uint32_t>(window_->GetFramebufferWidth());
        swapchain_config.height =
            static_cast<uint32_t>(window_->GetFramebufferHeight());
        swapchain_config.max_frames_in_flight = config.max_frames_in_flight;
        swapchain_config.vsync = window_config.vsync;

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

        if (!swapchain_->Initialize(
                rhi_device_.get(), native_surface, swapchain_config)) {
            LOG_ERROR("Failed to initialize swapchain");
            return false;
        }

        // Initialize renderer
        renderer_ = rhi_device_->CreateRenderer();
        if (!renderer_->Initialize(rhi_device_.get(), swapchain_.get(),
                                   *resource_locator_)) {
            LOG_ERROR("Failed to initialize renderer");
            return false;
        }
        renderer_->SetPerformanceStats(performance_stats_.get());
        renderer_->SetRenderThreadingConfig(config_.render_threading);

        resource_manager_ =
            std::make_unique<ResourceManager>(rhi_device_.get(),
                                              *resource_locator_);
        render_assets_ = std::make_unique<RenderAssetManager>(
            resource_manager_.get(), renderer_.get());
        render_assets_->SetShaderHotReloadConfig({
            .enabled = config_.enable_shader_hot_reload,
            .poll_interval = std::chrono::milliseconds(
                config_.shader_hot_reload_poll_interval_ms),
            .debounce = std::chrono::milliseconds(
                config_.shader_hot_reload_debounce_ms),
        });
        
        LOG_INFO("Renderer initialized successfully");

        const bool needs_performance_overlay =
            config_.enable_performance_stats &&
            config_.performance_stats.show_overlay;
        if (config_.enable_tool_ui || needs_performance_overlay) {
            tool_ui_backend_ = CreateToolUIBackend(config.graphics_backend);
            if (!tool_ui_backend_ || !tool_ui_backend_->Initialize(
                    window_.get(), rhi_device_.get(), swapchain_.get(),
                    config_.ui_font_paths)) {
                LOG_ERROR("Failed to initialize the ToolUI backend");
                return false;
            }
            tool_ui_backend_->SetPerformanceStats(performance_stats_.get());
            tool_ui_backend_->SetRenderer(renderer_.get());
        }

        if (config_.enable_overlay_ui) {
            overlay_renderer_ = std::make_unique<OverlayRenderer>();
            if (!overlay_renderer_->Initialize(
                    renderer_.get(), rhi_device_.get(),
                    config_.ui_font_paths)) {
                LOG_ERROR("Failed to initialize the Runtime Overlay UI");
                return false;
            }
        }

        if (tool_ui_backend_ || overlay_renderer_) {
            renderer_->SetLateRenderGraphCallback(
                [this](RenderGraph& graph, const RenderFrameData&,
                       uint32_t image_index) {
                    if (overlay_renderer_ &&
                        overlay_renderer_->HasDrawCommands()) {
                        overlay_renderer_->AddRenderGraphPass(
                            graph, image_index);
                    }
                    if (tool_ui_backend_) {
                        graph.AddPass(
                            "Tool UI",
                            [this](RenderGraphPassBuilder& builder) {
                                for (TextureHandle texture :
                                     tool_ui_backend_
                                         ->GetFrameTextureReads()) {
                                    builder.ReadTexture(texture);
                                }
                                builder.WriteBackbuffer(
                                    RenderGraphAttachmentOps::LoadStore());
                            },
                            [this, image_index](
                                const RenderGraphContext& context) {
                                const RenderGraphAttachmentOps color_ops =
                                    context.GetAttachmentOps(
                                        RenderGraphResource::Backbuffer(),
                                        RenderGraphTextureAccess::ColorAttachment,
                                        RenderGraphAttachmentOps::LoadStore());
                                return context.renderer
                                    ->RenderBackbufferOverlayPass(
                                        context.command_buffer, image_index,
                                        [this](IRHICommandBuffer*
                                                   command_buffer) {
                                            tool_ui_backend_->Render(
                                                command_buffer);
                                        },
                                        color_ops);
                            });
                    }
                });
        }
        
        // Initialize scene manager
        scene_ = std::make_unique<Scene>();
        LOG_INFO("Scene manager initialized");
        
        // Create synchronization objects
        if (!CreateSyncObjects()) {
            LOG_ERROR("Failed to create synchronization objects");
            return false;
        }
        if (config_.enable_cascaded_shadows &&
            !InitializeCascadedShadows()) {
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
        }
        
        // Create semaphores and fences using RHI abstraction
        image_available_semaphores_.resize(max_frames);
        render_finished_semaphores_.resize(max_frames);
        in_flight_fences_.resize(max_frames);
        
        for (size_t i = 0; i < max_frames; ++i) {
            // Create semaphores
            image_available_semaphores_[i] = CreateRHISemaphore(rhi_device_.get());
            render_finished_semaphores_[i] = CreateRHISemaphore(rhi_device_.get());
            
            // Create fence (start signaled so first frame can proceed)
            in_flight_fences_[i] = CreateRHIFence(rhi_device_.get(), true);
            
            if (!image_available_semaphores_[i] || !render_finished_semaphores_[i] || !in_flight_fences_[i]) {
                LOG_ERROR("Failed to create synchronization objects for frame {}", i);
                CleanupSyncObjects();
                return false;
            }
        }
        
        current_frame_ = 0;
        LOG_INFO("Created {} frames in flight", max_frames);
        return true;
    }

    void Engine::CleanupSyncObjects() {
        // Clear all sync objects (they will be destroyed automatically via unique_ptr)
        image_available_semaphores_.clear();
        render_finished_semaphores_.clear();
        in_flight_fences_.clear();
        command_buffers_.clear();
    }

    void Engine::Run() {
        LOG_DEBUG("Engine Run()");

        auto last_time = std::chrono::high_resolution_clock::now();
        running_ = true;
        elapsed_time_ = 0.0f;
        if (application_ && !application_started_) {
            application_->OnStart(*this);
            application_started_ = true;
        }

        const auto limit_frame_rate = [this, &last_time]() {
            const uint32_t target_fps = GetTargetFPS();
            if (target_fps == 0) {
                return;
            }
            const auto frame_interval =
                std::chrono::duration<double>(
                    1.0 / static_cast<double>(target_fps));
            const auto deadline = last_time +
                std::chrono::duration_cast<
                    std::chrono::high_resolution_clock::duration>(
                        frame_interval);
            const auto coarse_deadline = deadline -
                std::chrono::microseconds(750);
            if (std::chrono::high_resolution_clock::now() < coarse_deadline) {
                std::this_thread::sleep_until(coarse_deadline);
            }
            while (std::chrono::high_resolution_clock::now() < deadline) {
                std::this_thread::yield();
            }
        };

        while (!shutdown_requested_) {
            const uint32_t max_frames =
                static_cast<uint32_t>(command_buffers_.size());
            uint32_t image_index = 0;
            IRHICommandBuffer* command_buffer =
                command_buffers_[current_frame_].get();
            RenderFrameData frame_data;
            RenderGraph render_graph;
            FrameRunContext phase_context;
            phase_context.engine = this;
            phase_context.last_time = &last_time;
            phase_context.max_frames = max_frames;
            phase_context.image_index = &image_index;
            phase_context.command_buffer = command_buffer;
            phase_context.frame_data = &frame_data;
            phase_context.render_graph = &render_graph;
            if (!phase_context.Execute()) {
                if (shutdown_requested_) {
                    break;
                }
                limit_frame_rate();
                continue;
            }
            limit_frame_rate();
        }

        running_ = false;

        if (application_ && application_started_) {
            application_->OnShutdown(*this);
            application_started_ = false;
        }

        // Wait for GPU to finish before cleanup
        if (renderer_) {
            renderer_->WaitIdle();
        }

        LOG_INFO("Engine loop ended");
    }

    void Engine::RequestShutdown() {
        shutdown_requested_ = true;
        if (window_) {
            window_->RequestClose();
        }
    }

    void Engine::RequestScreenshot(std::string output_path) {
        screenshot_request_path_ = std::move(output_path);
    }

    bool Engine::InitializeCascadedShadows() {
        if (!renderer_ || !rhi_device_ || command_buffers_.empty()) {
            return false;
        }
        if (renderer_) {
            renderer_->WaitIdle();
        }
        cascaded_shadows_ = std::make_unique<CascadedShadowMap>();
        const std::string depth_shader =
            "engine://shaders/csm_depth.vert.slang";
        const std::string instanced_depth_shader =
            "engine://shaders/csm_instanced_depth.vert.slang";
        if (!cascaded_shadows_->Initialize(
                rhi_device_.get(), renderer_.get(), depth_shader,
                config_.cascaded_shadows, GetFramesInFlight(),
                instanced_depth_shader)) {
            cascaded_shadows_.reset();
            return false;
        }
        return true;
    }

    bool Engine::SetCascadedShadowsEnabled(bool enabled) {
        config_.enable_cascaded_shadows = enabled;
        if (!enabled) {
            return true;
        }
        return cascaded_shadows_ || InitializeCascadedShadows();
    }

    bool Engine::AreCascadedShadowsEnabled() const {
        return config_.enable_cascaded_shadows;
    }

    bool Engine::SetCascadedShadowConfig(
        const CascadedShadowConfig& config) {
        const bool requires_recreation = cascaded_shadows_ &&
            config.resolution != config_.cascaded_shadows.resolution;
        config_.cascaded_shadows = config;
        if (!config_.enable_cascaded_shadows || !renderer_) {
            return true;
        }
        if (cascaded_shadows_ && !requires_recreation) {
            cascaded_shadows_->GetConfig() = config;
            return true;
        }
        return InitializeCascadedShadows();
    }

    const CascadedShadowConfig& Engine::GetCascadedShadowConfig() const {
        return config_.cascaded_shadows;
    }

    void Engine::SetPhysicsPaused(bool paused) {
        physics_paused_ = paused;
        if (!physics_paused_) {
            physics_step_requests_ = 0;
        }
    }

    void Engine::StepPhysicsOnce() {
        if (physics_world_) {
            ++physics_step_requests_;
        }
    }

    bool Engine::LoadEnvironmentMap(
        const std::string& path, uint32_t cube_face_size, float intensity,
        bool create_skybox, SceneNode** out_skybox) {
        if (out_skybox) {
            *out_skybox = nullptr;
        }
        if (!render_assets_ || !scene_) {
            LOG_ERROR("Cannot load environment map before engine initialization");
            return false;
        }

        EnvironmentTextureHandles handles =
            render_assets_->LoadEnvironmentMap(path, cube_face_size);
        if (!handles.IsValid()) {
            LOG_WARN("Failed to load environment map: {}", path);
            return false;
        }

        RenderEnvironment environment = scene_->GetEnvironment();
        environment.skybox = handles.skybox;
        environment.irradiance = handles.irradiance;
        environment.prefiltered = handles.prefiltered;
        environment.brdf_lut = handles.brdf_lut;
        environment.intensity = intensity;
        scene_->SetEnvironment(environment);

        if (!create_skybox) {
            return true;
        }

        SceneNode* skybox = CreateSkybox(handles.skybox, intensity);
        if (out_skybox) {
            *out_skybox = skybox;
        }
        if (!skybox) {
            LOG_WARN("Environment map was applied, but skybox creation failed");
        }
        return true;
    }

    SceneNode* Engine::CreateSkybox(
        TextureHandle skybox, float intensity, const std::string& name) {
        if (!scene_ || !render_assets_ || skybox == INVALID_TEXTURE) {
            LOG_ERROR("Cannot create skybox: missing scene, render assets, or texture");
            return nullptr;
        }

        const ShaderHandle skybox_shader = render_assets_->LoadShader(
            "engine://shaders/skybox.leshader");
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
            render_assets_->UploadMeshData(
                skybox_mesh, "engine:skybox_triangle");
        if (skybox_mesh_handle == INVALID_MESH) {
            LOG_ERROR("Failed to upload skybox mesh");
            return nullptr;
        }

        auto skybox_node = scene_->CreateNodeForSetup(name);
        skybox_node->SetFrustumCullingEnabled(false);
        skybox_node->SetMesh(skybox_mesh_handle);

        Material skybox_material;
        skybox_material.SetShader(skybox_shader);
        skybox_material.SetTexture("gSkyboxMap", skybox);
        skybox_material.SetFloat("skyboxIntensity", intensity);
        RenderState& skybox_state = skybox_material.GetRenderState();
        skybox_state.render_queue = RenderQueue::Skybox;
        skybox_state.cull_mode = CullMode::None;
        skybox_state.depth_compare_op = DepthCompareOp::LessOrEqual;
        skybox_state.depth_write_enable = false;
        const MaterialHandle skybox_material_handle =
            render_assets_->CreateMaterialHandle(skybox_material);
        if (skybox_material_handle == INVALID_MATERIAL) {
            LOG_ERROR("Failed to create skybox material resource");
            scene_->RemoveNode(skybox_node->GetHandle());
            return nullptr;
        }
        skybox_node->SetMaterialHandle(skybox_material_handle);

        SceneNode* raw_skybox = skybox_node;
        skybox_node->SetUpdateCallback([this, raw_skybox](float) {
            if (!scene_ || !raw_skybox) {
                return;
            }
            Camera* camera = scene_->GetActiveCamera();
            if (!camera) {
                return;
            }
            const Mat4 view_without_translation =
                Mat4(Mat3(camera->GetViewMatrix()));
            raw_skybox->SetViewProjection(
                camera->GetProjectionMatrix() * view_without_translation,
                camera->GetPosition());
        });

        return skybox_node;
    }

    void Engine::SetApplication(Application* application) {
        if (application_ && application_started_) {
            application_->OnShutdown(*this);
            application_started_ = false;
        }
        application_ = application;
    }
    
    void Engine::Shutdown() {
        LOG_INFO("Engine Shutdown()");
        shutdown_requested_ = true;
        running_ = false;
        physics_paused_ = false;
        physics_step_requests_ = 0;
        physics_fixed_step_accumulator_ = 0.0f;

        if (application_ && application_started_) {
            application_->OnShutdown(*this);
            application_started_ = false;
        }
        
        // 1. First, wait for all GPU operations to complete
        // This ensures no command buffers or resources are in use
        if (rhi_device_) {
            rhi_device_->WaitIdle();
        }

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
        
        if (physics_world_) {
            physics_world_->Shutdown();
            physics_world_.reset();
        }
        if (audio_system_) {
            audio_system_->Shutdown();
            audio_system_.reset();
        }
        performance_stats_.reset();

        // 2. Clear scene (destroy all nodes)
        if (scene_) {
            scene_->Clear();
            scene_.reset();
        }

        render_assets_.reset();
        resource_manager_.reset();

        // 3. Cleanup renderer resources (shaders, meshes, pipelines, etc.)
        if (renderer_) {
            renderer_->Cleanup();
            renderer_.reset();
        }
        resource_locator_.reset();
        runtime_paths_.reset();
        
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

        input_system_.reset();
        event_bus_.reset();
        
        LOG_INFO("Engine shutdown complete");
    }

    ToolUI* Engine::GetToolUI() const {
        return tool_ui_backend_.get();
    }

    OverlayUI* Engine::GetOverlayUI() const {
        return overlay_renderer_ ? &overlay_renderer_->GetUI() : nullptr;
    }

    InputCaptureState Engine::GetInputCaptureState() const {
        return input_system_ ? input_system_->GetCaptureState()
                             : InputCaptureState{};
    }

    bool Engine::IsKeyboardInputCaptured() const {
        return input_system_ && input_system_->IsKeyboardCaptured();
    }

    bool Engine::IsMouseInputCaptured() const {
        return input_system_ && input_system_->IsMouseCaptured();
    }
}
