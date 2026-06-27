#pragma once

#include "leisure/audio/audio_system.h"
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
#include <vector>

namespace leisure {
    class IRHICommandBuffer;
    class OverlayRenderer;
    class ToolUIBackend;

    /**
     * @brief Engine configuration.
     */
    struct EngineConfig {
        std::string application_name = "Leisure Engine";
        std::string window_title = "Leisure Engine";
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
         * @brief Render callback function type.
         * Called each frame to allow application to update scene and submit draw calls.
         * 
         * Application should update scene logic and call scene->SubmitDrawCalls().
         * 
         * @param delta_time Time elapsed since last frame in seconds.
         */
        using RenderCallback = std::function<void(float delta_time)>;
        using ToolUICallback = std::function<void(ToolUI&)>;
        using OverlayUICallback =
            std::function<void(OverlayUI&, const RenderFrameData&)>;
        using PreRenderCallback =
            std::function<void(IRHICommandBuffer*, const RenderFrameData&)>;
        using RenderGraphCallback =
            std::function<void(RenderGraph&, const RenderFrameData&)>;
        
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
        AudioSystem* GetAudioSystem() const { return audio_system_.get(); }
        PerformanceStats* GetPerformanceStats() const {
            return performance_stats_.get();
        }
        ToolUI* GetToolUI() const;
        OverlayUI* GetOverlayUI() const;
        uint32_t GetCurrentFrameIndex() const { return current_frame_; }
        uint32_t GetFramesInFlight() const {
            return static_cast<uint32_t>(command_buffers_.size());
        }
        
        /**
         * @brief Sets a render callback to be called each frame.
         * 
         * The callback is invoked during the render loop, allowing application
         * to update scene logic and submit draw calls via Scene::SubmitDrawCalls().
         * 
         * @param callback Function to call each frame. Pass nullptr to clear.
         */
        void SetRenderCallback(RenderCallback callback) { render_callback_ = std::move(callback); }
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

    private:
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
        std::unique_ptr<Scene> scene_;
        RenderCallback render_callback_;  // Application render callback
        ToolUICallback tool_ui_callback_;
        OverlayUICallback overlay_ui_callback_;
        PreRenderCallback pre_render_callback_;
        RenderGraphCallback render_graph_callback_;
        std::unique_ptr<ToolUIBackend> tool_ui_backend_;
        std::unique_ptr<OverlayRenderer> overlay_renderer_;
        
        // Frame management (managed by Engine, not Swapchain)
        uint32_t current_frame_ = 0;
        bool running_ = false;
        bool shutdown_requested_ = false;
        std::vector<std::unique_ptr<IRHICommandBuffer>> command_buffers_;
        std::vector<std::unique_ptr<IRHISemaphore>> image_available_semaphores_;
        std::vector<std::unique_ptr<IRHISemaphore>> render_finished_semaphores_;
        std::vector<std::unique_ptr<IRHIFence>> in_flight_fences_;
    };
}
