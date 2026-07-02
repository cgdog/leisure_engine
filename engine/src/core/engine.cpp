#include "leisure/core/engine.h"
#include "leisure/core/application.h"
#include "leisure/events/application_events.h"
#include "leisure/core/render_asset_manager.h"
#include "leisure/core/resource_manager.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_factory.h"
#include "leisure/ui/performance_stats_ui.h"
#include "ui/overlay_renderer.h"
#include "ui/tool_ui_backend.h"
#include <leisure/core/logger.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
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

        std::string ResolveRuntimeShaderPath(
            const std::string& shader_directory,
            const char* shader_name) {
            std::vector<std::filesystem::path> candidates;
            const std::filesystem::path configured_dir(shader_directory);
            candidates.push_back(configured_dir / shader_name);
            candidates.push_back(
                std::filesystem::current_path() / configured_dir /
                shader_name);
            candidates.push_back(
                std::filesystem::current_path() / "shaders" / shader_name);

            for (const auto& candidate : candidates) {
                std::error_code exists_error;
                if (!std::filesystem::exists(candidate, exists_error)) {
                    continue;
                }
                std::error_code canonical_error;
                const std::filesystem::path canonical =
                    std::filesystem::weakly_canonical(
                        candidate, canonical_error);
                return canonical_error ? candidate.string()
                                       : canonical.string();
            }

            return candidates.front().string();
        }
    }  // namespace

    Engine::Engine() {
    }

    Engine::~Engine() {
        Shutdown();
        
        LOG_INFO("Engine destroyed");
    }

    bool Engine::Initialize(const EngineConfig& config) {
        LOG_INFO("Engine Initialize()");

        config_ = config;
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
        event_bus_ = std::make_unique<EventBus>();
        input_system_ = std::make_unique<InputSystem>();
        if (config.enable_audio) {
            audio_system_ = std::make_unique<AudioSystem>();
            if (!audio_system_->Initialize(config.audio)) {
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
        
        if (!swapchain_->Initialize(rhi_device_.get(), window_.get(), swapchain_config)) {
            LOG_ERROR("Failed to initialize swapchain");
            return false;
        }

        // Initialize renderer
        renderer_ = rhi_device_->CreateRenderer();
        if (!renderer_->Initialize(rhi_device_.get(), swapchain_.get())) {
            LOG_ERROR("Failed to initialize renderer");
            return false;
        }
        renderer_->SetPerformanceStats(performance_stats_.get());

        ResourceManager::Config resource_config;
        resource_config.search_paths = config_.asset_search_paths;
        resource_manager_ =
            std::make_unique<ResourceManager>(rhi_device_.get(),
                                              std::move(resource_config));
        render_assets_ = std::make_unique<RenderAssetManager>(
            resource_manager_.get(), renderer_.get());
        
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
                    config_.shader_directory, config_.ui_font_paths)) {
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
                                builder.WriteBackbuffer();
                            },
                            [this, image_index](
                                const RenderGraphContext& context) {
                                return context.renderer
                                    ->RenderBackbufferOverlayPass(
                                        context.command_buffer, image_index,
                                        [this](IRHICommandBuffer*
                                                   command_buffer) {
                                            tool_ui_backend_->Render(
                                                command_buffer);
                                        });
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

        while (!shutdown_requested_) {
            if (input_system_) {
                input_system_->BeginFrame();
            }
            if (!window_->Update()) {
                shutdown_requested_ = true;
                break;
            }
            if (input_system_) {
                input_system_->Update();
            }

            // Calculate delta time
            auto current_time = std::chrono::high_resolution_clock::now();
            float delta_time = std::chrono::duration<float>(current_time - last_time).count();
            last_time = current_time;
            elapsed_time_ += delta_time;
            const auto cpu_frame_start =
                std::chrono::high_resolution_clock::now();

            if (performance_stats_) {
                performance_stats_->BeginFrame(delta_time);
            }
            if (audio_system_) {
                audio_system_->Update();
            }
            
            uint32_t max_frames = static_cast<uint32_t>(command_buffers_.size());

            // Wait for the previous frame to finish
            in_flight_fences_[current_frame_]->Wait(UINT64_MAX);

            // Free descriptor sets from the frame slot whose fence just completed.
            if (renderer_) {
                renderer_->ResetDescriptorPool(current_frame_);
            }

            // Acquire next image from swapchain (signal semaphore when ready)
            uint32_t image_index = 0;
            if (!swapchain_->AcquireNextImage(image_index, image_available_semaphores_[current_frame_].get(), nullptr)) {
                LOG_WARN("Failed to acquire swapchain image");
                continue;
            }

            // Reset fence before using it
            in_flight_fences_[current_frame_]->Reset();

            // Get the command buffer for this frame
            auto& command_buffer = command_buffers_[current_frame_];

            // Reset command buffer before recording new commands
            command_buffer->Reset();

            // Begin command buffer recording
            if (!command_buffer->Begin()) {
                LOG_ERROR("Failed to begin command buffer");
                continue;
            }

            // Set depth attachment on the command buffer
            if (swapchain_) {
                command_buffer->SetDepthAttachment(
                    swapchain_->GetDepthImage(),
                    swapchain_->GetDepthImageView()
                );
            }

            if (tool_ui_backend_) {
                tool_ui_backend_->BeginFrame();
                if (performance_stats_ &&
                    performance_stats_->IsOverlayVisible()) {
                    DrawPerformanceStatsUI(
                        *tool_ui_backend_,
                        performance_stats_->GetSnapshot(),
                        &localization_);
                }
                if (tool_ui_callback_) tool_ui_callback_(*tool_ui_backend_);
                tool_ui_backend_->EndFrame();
            }

            if (application_) {
                application_->OnUpdate(*this, delta_time);
            }
            if (update_callback_) {
                update_callback_(delta_time);
            }

            if (physics_world_) {
                physics_world_->Update(delta_time);
            }
            
            // Update scene (call update callbacks on all nodes)
            if (scene_) {
                scene_->Update(delta_time);
                if (renderer_) {
                    scene_->UpdateActiveCameraRenderView(
                        renderer_->GetRenderWidth(),
                        renderer_->GetRenderHeight(),
                        elapsed_time_);
                }
            }

            RenderFrameData frame_data;
            if (scene_) {
                scene_->BuildRenderFrameData(&frame_data);
            }
            renderer_->SubmitFrameData(frame_data);
            if (overlay_renderer_) {
                float dpi_scale = 1.0f;
                if (window_) {
                    const int content_width =
                        std::max(1, window_->GetContentWidth());
                    const int content_height =
                        std::max(1, window_->GetContentHeight());
                    const float scale_x =
                        static_cast<float>(std::max(
                            1u, renderer_->GetRenderWidth())) /
                        static_cast<float>(content_width);
                    const float scale_y =
                        static_cast<float>(std::max(
                            1u, renderer_->GetRenderHeight())) /
                        static_cast<float>(content_height);
                    dpi_scale = std::max(0.01f, (scale_x + scale_y) * 0.5f);
                }
                overlay_renderer_->BeginFrame(
                    std::max(1u, renderer_->GetRenderWidth()),
                    std::max(1u, renderer_->GetRenderHeight()),
                    dpi_scale);
                if (overlay_ui_callback_) {
                    overlay_ui_callback_(
                        overlay_renderer_->GetUI(), frame_data);
                }
            }
            RenderGraph render_graph;
            if (pre_render_callback_) {
                render_graph.AddPass(
                    "Legacy Pre-Render",
                    nullptr,
                    [&](const RenderGraphContext&) {
                        pre_render_callback_(
                            command_buffer.get(), frame_data);
                        return true;
                    });
            }
            if (render_graph_callback_) {
                render_graph_callback_(render_graph, frame_data);
            }

            // Render the frame (process all pending draw calls)
            if (!renderer_->RenderFrame(
                    command_buffer.get(), image_index, current_frame_,
                    &render_graph)) {
                LOG_ERROR("Failed to render frame");
                continue;
            }

            // End command buffer recording
            if (!command_buffer->End()) {
                LOG_ERROR("Failed to end command buffer");
                continue;
            }

            // Submit command buffer with proper synchronization
            command_buffer->Submit(
                image_available_semaphores_[current_frame_].get(),
                render_finished_semaphores_[current_frame_].get(),
                in_flight_fences_[current_frame_].get()
            );

            if (!screenshot_request_path_.empty()) {
                in_flight_fences_[current_frame_]->Wait(UINT64_MAX);
                RHISwapchainCapture capture;
                if (swapchain_->CaptureImage(image_index, &capture) &&
                    SaveRGBA8AsBMP(screenshot_request_path_, capture)) {
                    LOG_INFO("Saved screenshot '{}'",
                             screenshot_request_path_);
                } else {
                    LOG_ERROR("Failed to save screenshot '{}'",
                              screenshot_request_path_);
                }
                screenshot_request_path_.clear();
            }

            // Present the frame
            if (!swapchain_->Present(image_index, render_finished_semaphores_[current_frame_].get())) {
                LOG_WARN("Failed to present frame");
            }

            if (performance_stats_) {
                const auto cpu_frame_end =
                    std::chrono::high_resolution_clock::now();
                const float cpu_frame_time_ms =
                    std::chrono::duration<float, std::milli>(
                        cpu_frame_end - cpu_frame_start).count();
                performance_stats_->EndFrame(cpu_frame_time_ms);
            }

            // Move to next frame
            current_frame_ = (current_frame_ + 1) % max_frames;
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

    bool Engine::LoadEnvironmentMap(
        const std::string& path, uint32_t cube_face_size, float intensity,
        bool create_skybox, std::shared_ptr<SceneNode>* out_skybox) {
        if (out_skybox) {
            out_skybox->reset();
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

        std::shared_ptr<SceneNode> skybox =
            CreateSkybox(handles.skybox, intensity);
        if (out_skybox) {
            *out_skybox = skybox;
        }
        if (!skybox) {
            LOG_WARN("Environment map was applied, but skybox creation failed");
        }
        return true;
    }

    std::shared_ptr<SceneNode> Engine::CreateSkybox(
        TextureHandle skybox, float intensity, const std::string& name) {
        if (!scene_ || !render_assets_ || skybox == INVALID_TEXTURE) {
            LOG_ERROR("Cannot create skybox: missing scene, render assets, or texture");
            return nullptr;
        }

        MaterialPipelineDesc skybox_desc;
        skybox_desc.vertex_shader =
            ResolveRuntimeShaderPath(config_.shader_directory,
                                     "skybox.vert.slang");
        skybox_desc.fragment_shader =
            ResolveRuntimeShaderPath(config_.shader_directory,
                                     "skybox.frag.slang");
        skybox_desc.pipeline_state.cull_mode = CullMode::None;
        skybox_desc.pipeline_state.depth_test_enable = false;
        skybox_desc.pipeline_state.depth_write_enable = false;
        skybox_desc.pipeline_state.depth_compare_op = DepthCompareOp::Always;

        auto skybox_shader =
            render_assets_->LoadMaterialShader(skybox_desc, name + "_shader");
        if (!skybox_shader) {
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

        auto skybox_node = scene_->CreateNode(name);
        skybox_node->SetFrustumCullingEnabled(false);
        skybox_node->SetMesh(skybox_mesh_handle);

        Material skybox_material;
        skybox_material.SetShader(skybox_shader);
        skybox_material.SetTexture("gSkyboxMap", skybox);
        skybox_material.SetFloat("skyboxIntensity", intensity);
        skybox_node->SetMaterial(skybox_material);

        SceneNode* raw_skybox = skybox_node.get();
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
}
