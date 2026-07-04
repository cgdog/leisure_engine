#pragma once

#include "leisure/audio/audio_system.h"
#include "leisure/core/localization.h"
#include "leisure/core/window.h"
#include "leisure/core/performance_stats.h"
#include "leisure/events/event_bus.h"
#include "leisure/input/input_system.h"
#include "leisure/physics/physics_world.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/render/renderer.h"
#include "leisure/render/render_graph.h"
#include "leisure/scene/scene.h"
#include "leisure/ui/overlay_ui.h"
#include "leisure/ui/tool_ui.h"
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace leisure {
    class Application;
    class IRHICommandBuffer;
    class OverlayRenderer;
    class RenderAssetManager;
    class ResourceManager;
    class ToolUIBackend;

    /**
     * @brief Engine configuration.
     */
    struct EngineConfig {
        std::string application_name = "Leisure Engine";
        std::string window_title = "Leisure Engine";
        RHIBackend graphics_backend =
#if defined(LEISURE_DEFAULT_RHI_BACKEND_METAL)
            RHIBackend::Metal;
#elif defined(LEISURE_DEFAULT_RHI_BACKEND_D3D12)
            RHIBackend::D3D12;
#else
            RHIBackend::Vulkan;
#endif
        uint32_t window_width = 1280;
        uint32_t window_height = 720;
        bool vsync = true;
        bool enable_tool_ui = false;
        bool enable_overlay_ui = false;
        std::string shader_directory = "engine/shaders";
        bool enable_performance_stats = false;
        PerformanceStatsConfig performance_stats;
        bool enable_physics = false;
        PhysicsWorldConfig physics;
        bool enable_audio = false;
        AudioSystemConfig audio;
        RenderThreadingConfig render_threading;
        std::vector<std::string> asset_search_paths;
        std::vector<std::string> ui_font_paths;
        
        /**
         * @brief Maximum number of frames that can be processed simultaneously.
         * 
         * Typical values:
         * - 2: Low latency, suitable for competitive games
         * - 3: Balanced performance (default)
         * - 4+: Higher throughput, but increased input lag
         */
        uint32_t max_frames_in_flight = 3;
    };

    /**
     * @brief Main engine class that manages the application lifecycle.
     */
    class Engine {
    public:
        /**
         * @brief Per-frame game update callback.
         *
         * Called before physics, SceneNode scripts, and render-frame extraction.
         */
        using UpdateCallback = std::function<void(float delta_time)>;
        using RenderCallback = UpdateCallback;
        using ToolUICallback = std::function<void(ToolUI&)>;
        using OverlayUICallback =
            std::function<void(OverlayUI&, const RenderFrameData&)>;
        using PreRenderCallback =
            std::function<void(IRHICommandBuffer*, const RenderFrameData&)>;
        using RenderGraphCallback =
            std::function<void(RenderGraph&, const RenderFrameData&)>;
        using CloseRequestCallback = std::function<bool()>;
        
        /**
         * @brief Constructs an Engine object.
         */
        Engine();

        /**
         * @brief Destroys the Engine object.
         */
        ~Engine();

        /**
         * @brief Initializes the engine and all subsystems.
         * 
         * @param config Engine configuration.
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize(const EngineConfig& config = EngineConfig());

        /**
         * @brief Runs the main engine loop.
         */
        void Run();

        /**
         * @brief Requests the main loop to exit at the next safe point.
         */
        void RequestShutdown();

        /**
         * @brief Captures the next presented frame to an uncompressed BMP file.
         *
         * Intended for visual tests, screenshots, and documentation tooling.
         * The capture stalls the GPU on the requested frame.
         */
        void RequestScreenshot(std::string output_path);

        /**
         * @brief Returns true while the main loop is active.
         */
        bool IsRunning() const { return running_; }

        /**
         * @brief Returns true after application or window shutdown is requested.
         */
        bool IsShutdownRequested() const { return shutdown_requested_; }
        
        /**
         * @brief Shuts down the engine.
         */
        void Shutdown();
        
        /**
         * @brief Gets the RHI device.
         */
        IRHIDevice* GetDevice() const { return rhi_device_.get(); }
        
        /**
         * @brief Gets the swapchain.
         */
        IRHISwapchain* GetSwapchain() const { return swapchain_.get(); }
        
        /**
         * @brief Gets the renderer.
         */
        IRenderer* GetRenderer() const { return renderer_.get(); }
        
        /**
         * @brief Gets the active scene.
         */
        Scene* GetScene() { return scene_.get(); }

        /**
         * @brief Gets the window.
         */
        IWindow* GetWindow() const { return window_.get(); }
        EventBus* GetEventBus() const { return event_bus_.get(); }
        InputSystem* GetInputSystem() const { return input_system_.get(); }
        PhysicsWorld* GetPhysicsWorld() const { return physics_world_.get(); }
        /**
         * @brief Pauses or resumes automatic per-frame physics simulation.
         */
        void SetPhysicsPaused(bool paused);
        bool IsPhysicsPaused() const { return physics_paused_; }
        /**
         * @brief Runs one fixed physics step on the next frame.
         */
        void StepPhysicsOnce();
        AudioSystem* GetAudioSystem() const { return audio_system_.get(); }
        PerformanceStats* GetPerformanceStats() const {
            return performance_stats_.get();
        }
        Localization* GetLocalization() { return &localization_; }
        const Localization* GetLocalization() const {
            return &localization_;
        }
        ResourceManager* GetResourceManager() const {
            return resource_manager_.get();
        }
        RenderAssetManager* GetRenderAssets() const {
            return render_assets_.get();
        }
        void SetRenderThreadingConfig(RenderThreadingConfig config) {
            config_.render_threading = config;
            if (renderer_) {
                renderer_->SetRenderThreadingConfig(std::move(config));
            }
        }
        RenderThreadingConfig GetRenderThreadingConfig() const {
            return renderer_ ? renderer_->GetRenderThreadingConfig()
                             : config_.render_threading;
        }
        void SetMultithreadedRenderingEnabled(bool enabled) {
            config_.render_threading.enabled = enabled;
            if (renderer_) {
                renderer_->SetMultithreadedRenderingEnabled(enabled);
            }
        }
        bool IsMultithreadedRenderingEnabled() const {
            return renderer_ ?
                renderer_->IsMultithreadedRenderingEnabled() :
                config_.render_threading.enabled;
        }
        RenderThreadingStats GetRenderThreadingStats() const {
            return renderer_ ? renderer_->GetRenderThreadingStats()
                             : RenderThreadingStats{};
        }
        ToolUI* GetToolUI() const;
        OverlayUI* GetOverlayUI() const;
        InputCaptureState GetInputCaptureState() const;
        bool IsKeyboardInputCaptured() const;
        bool IsMouseInputCaptured() const;
        uint32_t GetCurrentFrameIndex() const { return current_frame_; }
        uint32_t GetFramesInFlight() const {
            return static_cast<uint32_t>(command_buffers_.size());
        }

        /**
         * @brief Loads an HDR/EXR environment, applies it to the scene, and
         * optionally creates a renderable skybox node.
         */
        bool LoadEnvironmentMap(
            const std::string& path, uint32_t cube_face_size = 512,
            float intensity = 1.0f, bool create_skybox = true,
            std::shared_ptr<SceneNode>* out_skybox = nullptr);

        /**
         * @brief Creates a fullscreen-triangle skybox node for a cube texture.
         */
        std::shared_ptr<SceneNode> CreateSkybox(
            TextureHandle skybox, float intensity = 1.0f,
            const std::string& name = "skybox");
        
        /**
         * @brief Sets a game update callback to be called each frame.
         *
         * @param callback Function to call each frame. Pass nullptr to clear.
         */
        void SetUpdateCallback(UpdateCallback callback) {
            update_callback_ = std::move(callback);
        }
        /**
         * @brief Legacy name for SetUpdateCallback.
         */
        void SetRenderCallback(RenderCallback callback) {
            SetUpdateCallback(std::move(callback));
        }
        void SetApplication(Application* application);
        void SetToolUICallback(ToolUICallback callback) { tool_ui_callback_ = std::move(callback); }
        void SetOverlayUICallback(OverlayUICallback callback) {
            overlay_ui_callback_ = std::move(callback);
        }
        void SetPreRenderCallback(PreRenderCallback callback) {
            pre_render_callback_ = std::move(callback);
        }
        void SetRenderGraphCallback(RenderGraphCallback callback) {
            render_graph_callback_ = std::move(callback);
        }
        void SetCloseRequestCallback(CloseRequestCallback callback) {
            close_request_callback_ = std::move(callback);
        }

    private:
        struct FrameRunContext;

        /**
         * @brief Creates synchronization objects for frame management.
         */
        bool CreateSyncObjects();
        
        /**
         * @brief Cleans up synchronization objects.
         */
        void CleanupSyncObjects();

    private:
        EngineConfig config_;
        std::unique_ptr<IWindow> window_;
        std::unique_ptr<EventBus> event_bus_;
        std::unique_ptr<InputSystem> input_system_;
        std::unique_ptr<AudioSystem> audio_system_;
        std::unique_ptr<PhysicsWorld> physics_world_;
        std::unique_ptr<PerformanceStats> performance_stats_;
        std::unique_ptr<IRHIDevice> rhi_device_;
        std::unique_ptr<IRHISwapchain> swapchain_;
        std::unique_ptr<IRenderer> renderer_;
        std::unique_ptr<ResourceManager> resource_manager_;
        std::unique_ptr<RenderAssetManager> render_assets_;
        std::unique_ptr<Scene> scene_;
        UpdateCallback update_callback_;
        Application* application_ = nullptr;
        bool application_started_ = false;
        ToolUICallback tool_ui_callback_;
        OverlayUICallback overlay_ui_callback_;
        PreRenderCallback pre_render_callback_;
        RenderGraphCallback render_graph_callback_;
        CloseRequestCallback close_request_callback_;
        std::unique_ptr<ToolUIBackend> tool_ui_backend_;
        std::unique_ptr<OverlayRenderer> overlay_renderer_;
        Localization localization_;
        
        // Frame management (managed by Engine, not Swapchain)
        uint32_t current_frame_ = 0;
        float elapsed_time_ = 0.0f;
        bool running_ = false;
        bool shutdown_requested_ = false;
        bool physics_paused_ = false;
        uint32_t physics_step_requests_ = 0;
        float physics_fixed_step_accumulator_ = 0.0f;
        std::string screenshot_request_path_;
        std::vector<std::unique_ptr<IRHICommandBuffer>> command_buffers_;
        std::vector<std::unique_ptr<IRHISemaphore>> image_available_semaphores_;
        std::vector<std::unique_ptr<IRHISemaphore>> render_finished_semaphores_;
        std::vector<std::unique_ptr<IRHIFence>> in_flight_fences_;
    };
}
