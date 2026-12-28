#pragma once

#include "leisure/audio/audio_system.h"
#include "leisure/core/application.h"
#include "leisure/core/localization.h"
#include "leisure/core/memory.h"
#include "leisure/core/resource_manager.h"
#include "leisure/core/resource_locator.h"
#include "leisure/core/runtime_paths.h"
#include "leisure/core/window.h"
#include "leisure/core/world.h"
#include "leisure/core/performance_stats.h"
#include "leisure/events/event_bus.h"
#include "leisure/input/input_system.h"
#include "leisure/physics/physics_world.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/render/renderer.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/cascaded_shadow_config.h"
#include "leisure/scene/scene.h"
#include "leisure/ui/overlay_ui.h"
#include "leisure/ui/tool_ui.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace leisure {
    class CascadedShadowMap;
    class IRHICommandBuffer;
    class OverlayRenderer;
    class RenderAssetManager;
    class Renderer;
    class ResourceManager;
    class ToolUIBackend;
    namespace tooling { class FrameCaptureQueue; }
    namespace detail { class GpuFrameTrace; }

    /** A ticket is Pending until its requested frame has been copied and
     * published. Unknown includes zero and expired completion history. */
    enum class FrameCaptureStatus : uint8_t { Unknown, Pending, Saved, Failed };

    /** Observable lifecycle state of one Engine instance. */
    enum class EngineState : uint8_t {
        Created,
        Initializing,
        Ready,
        Running,
        Stopping,
        Stopped,
        Failed,
    };

    /** Initialization stage used by structured failure diagnostics. */
    enum class EngineInitializationStage : uint8_t {
        None,
        Validation,
        RuntimeServices,
        Window,
        Graphics,
        UserInterfaces,
        Finalization,
    };

    /** Stable diagnostic name for an initialization stage. */
    constexpr std::string_view
    ToString(EngineInitializationStage stage) noexcept {
        switch (stage) {
        case EngineInitializationStage::None:
            return "none";
        case EngineInitializationStage::Validation:
            return "validation";
        case EngineInitializationStage::RuntimeServices:
            return "runtime-services";
        case EngineInitializationStage::Window:
            return "window";
        case EngineInitializationStage::Graphics:
            return "graphics";
        case EngineInitializationStage::UserInterfaces:
            return "user-interfaces";
        case EngineInitializationStage::Finalization:
            return "finalization";
        }
        return "unknown";
    }

    /** Request-local result returned by Engine::Initialize. */
    struct EngineInitializationResult {
        bool success = false;
        EngineInitializationStage stage = EngineInitializationStage::None;
        std::string message;

        explicit operator bool() const { return success; }
    };

    enum class TransparentPresentationRequestResult {
        AlreadyCommitted,
        Queued,
        Unavailable,
    };

    enum class TransparentPresentationTransitionResult {
        None,
        Pending,
        Succeeded,
        Failed,
    };

    /** Observable desired/committed state for asynchronous alpha presentation. */
    struct TransparentPresentationState {
        bool capable = false;
        bool desired = false;
        bool committed = false;
        uint64_t requested_generation = 0;
        uint64_t completed_generation = 0;
        TransparentPresentationTransitionResult transition =
            TransparentPresentationTransitionResult::None;
    };

    /**
     * @brief Engine configuration.
     */
    struct EngineConfig {
        std::string application_name = "Leisure Engine";
        std::string window_title = "Leisure Engine";
        /** Graphics backend selected when this Engine instance starts. */
        RHIBackend graphics_backend = GetPlatformDefaultRHIBackend();
        /** Prefer high-performance graphics unless explicitly overridden.
         * Browser WebGPU treats this as a hint and controls final selection. */
        RHIAdapterPreference graphics_adapter_preference =
            kDefaultRHIAdapterPreference;
        /** Optional zero-based index in the selected backend's ordered list
         * of compatible graphics adapters. */
        std::optional<uint32_t> graphics_adapter_index;
        /**
         * Enables native graphics validation layers and DRED diagnostics.
         * Debug builds default on for development; optimized builds default
         * off so shipped games and examples avoid validation startup, memory,
         * and per-command costs. Applications may always override this.
         */
#if defined(NDEBUG)
        bool enable_graphics_debug_validation = false;
#else
        bool enable_graphics_debug_validation = true;
#endif
        uint32_t window_width = 1280;
        uint32_t window_height = 720;
        /** Whether the owned native window is visible during initialization. */
        bool window_initially_visible = true;
        /**
         * Creates the owned native window hidden and gates publication on a
         * submitted-frame fence plus successful Present. PlatformDefault uses
         * the platform's native hidden/reveal transaction; Windows uses an
         * application DWM cloak. ExternalOpaqueCover first presents a hidden
         * warm-up frame, shows the main window without activation beneath an
         * application-owned opaque cover, then requires a fresh full
         * render/submit/fence/Present on the following tick before committing
         * and invoking the one-shot handoff callback. This supersedes
         * window_initially_visible. External surfaces ignore the option because
         * their host owns visibility. Deferred fullscreen/shell changes can
         * still cause a later swapchain resize. Both modes are scheduling
         * contracts until physically validated for the selected compositor.
         */
        bool window_reveal_after_first_present = false;
        /**
         * Selects how an owned window is staged while
         * window_reveal_after_first_present is active. ExternalOpaqueCover is
         * a Windows-only strategy whose main window must be opaque,
         * undecorated, windowed, normally integrated, trayless, and
         * non-topmost during bootstrap. The application must create a separate
         * opaque, topmost, no-activate, input-blocking cover before the main
         * HWND, keep it alive beyond Engine teardown, and register a successful
         * one-shot handoff callback before the first Tick. That callback must
         * atomically publish the presented main HWND as temporary topmost
         * while hiding the cover, then call
         * IWindow::AdoptStartupTopmostLease().
         */
        FirstPresentRevealMode window_first_present_reveal_mode =
            FirstPresentRevealMode::PlatformDefault;
        /** Backend-neutral swapchain presentation goal. */
        PresentationPolicy presentation_policy =
            PresentationPolicy::Synchronized;
        WindowMode window_mode = WindowMode::Windowed;
        bool window_decorated = true;
        /** Initial logical transparency state exposed by IWindow. */
        bool window_transparent = false;
        /** Creates an alpha-composited surface so transparency can be enabled
         * later without making the initial window logically transparent. */
        bool window_transparency_capable = false;
        /** Persistent logical always-on-top preference. */
        bool window_always_on_top = false;
        bool window_mouse_passthrough = false;
        /** Initial focus/activation behavior for the desktop window. */
        WindowActivationPolicy window_activation_policy =
            WindowActivationPolicy::Normal;
        DesktopIntegrationMode desktop_integration =
            DesktopIntegrationMode::Normal;
        TrayIconConfig tray_icon{};
        /** Opt in to event-only ticks while the user-session display is
         * explicitly Off. Defaults false; unknown/unsupported and Dimmed do
         * not suspend. Normal simulation/audio updates and all GPU work stop,
         * while OnSuspendedTick and platform events continue at 50 ms cadence.
         * Applications own audio muting and wall-clock deadlines there. */
        bool suspend_when_display_off = false;
        /** Optional externally owned CAMetalLayer for macOS host embedding. */
        void* external_macos_metal_layer = nullptr;
        /**
         * @brief CPU-side frame-rate limit in frames per second.
         *
         * A non-positive value disables the explicit limit. Presentation
         * policy remains independent and may impose its own display pacing.
         */
        double frame_rate_limit = 0.0;
        bool enable_tool_ui = false;
        bool enable_overlay_ui = false;
        /** Enables development-time `.leshader` and stage dependency polling. */
        bool enable_shader_hot_reload = false;
        uint32_t shader_hot_reload_poll_interval_ms = 250;
        uint32_t shader_hot_reload_debounce_ms = 150;
        /** Input devices and built-in action-map settings. */
        InputSystemConfig input;
        /** Explicit runtime-root overrides for tools, tests, and editor hosts. */
        RuntimePathOverrides runtime_path_overrides;
        /** Optional sparse platform-call elapsed-time diagnostics. A finite
         * positive threshold emits runtime info records at/above that many
         * milliseconds; zero, negative and non-finite values disable them.
         * UTC brackets are for correlation only; durations use a monotonic
         * clock. Covers window event pumping (normal and hidden paths) and
         * pending presentation changes, not successful GPU submissions. */
        double platform_event_diagnostic_threshold_ms = 0.0;
        bool enable_performance_stats = false;
        PerformanceStatsConfig performance_stats;
        /** If a trace stream is open, records fence-correlated GPU frame markers. */
        bool enable_gpu_frame_trace = false;
        /** Engine-owned tagged allocators and frame arena settings. */
        MemorySystemConfig memory;
        bool enable_physics = false;
        PhysicsWorldConfig physics;
        bool enable_audio = false;
        AudioSystemConfig audio;
        /** Enables engine-managed directional cascaded shadows. */
        bool enable_cascaded_shadows = false;
        /** Settings used by the engine-managed directional shadow system. */
        CascadedShadowConfig cascaded_shadows;
        RenderThreadingConfig render_threading;
        /** UTF-8 physical font paths, searched before platform defaults by
         * ToolUI and OverlayUI. Resolve game:// URIs through RuntimePaths first;
         * absolute paths from GameResourceRoot() remain independent of cwd. */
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

    /** Format-neutral options for loading a renderable model into a Scene. */
    struct ModelLoadOptions {
        Scene* scene = nullptr;
        SceneNodeHandle parent;
        std::string name;
        Mat4 local_transform{1.0f};
        ShaderHandle material_shader = INVALID_SHADER;
        bool load_textures = true;
    };

    /** Result of parsing, uploading, and instantiating one model. */
    struct ModelLoadResult {
        SceneNodeHandle root;
        ModelResourceHandle resource;
        std::string error;

        explicit operator bool() const { return root.IsValid(); }
    };

    /**
     * @brief Main engine class that manages the application lifecycle.
     */
    class Engine {
    public:
        /**
         * Completes an application-owned cover handoff after a fully rendered
         * frame has been fenced and successfully presented.
         *
         * Return Completed only after the main surface and its temporary
         * topmost lease have been verified. CoverRestored lets Engine hide the
         * staged main surface. MainPreserved and Failed request terminal
         * shutdown without hiding the last potentially visible surface. The
         * callback runs on the Engine/window thread and receives the owned
         * window so it can atomically replace the cover with the presented
         * main surface and transfer temporary topmost ownership through
         * IWindow::AdoptStartupTopmostLease(). Engine callbacks must not throw;
         * report recoverable failure through the callback's return value.
         */
        using FirstPresentHandoffCallback =
            std::function<FirstPresentHandoffResult(IWindow&)>;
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
         * @return Structured success or the exact failed initialization stage.
         */
        EngineInitializationResult
        Initialize(const EngineConfig& config = EngineConfig());

        /** Returns the current explicit lifecycle state. */
        EngineState GetState() const { return state_; }

        /** Returns whether initialization committed and runtime APIs are live. */
        bool IsInitialized() const {
            return state_ == EngineState::Ready ||
                   state_ == EngineState::Running ||
                   state_ == EngineState::Stopping;
        }

        /** Runs the main loop without an application lifecycle receiver. */
        void Run();
        /** Runs the main loop with one explicitly borrowed Application. */
        void Run(Application& application);
        /** Runs a small application from one owning callback bundle. */
        void Run(ApplicationCallbacks callbacks);

        /** Advances one frame for an externally driven native host loop.
         *
         * The first call starts Application lifecycle callbacks. Return false
         * after shutdown or an accepted host/window close request.
         */
        bool Tick();
        /** Advances one externally driven frame for the same Application. */
        bool Tick(Application& application);

        /**
         * @brief Requests the main loop to exit at the next safe point.
         */
        void RequestShutdown();

        /**
         * @brief Changes the engine-owned desktop window presentation mode.
         *
         * Runtime mode changes preserve the previous windowed bounds. The
         * fullscreen mode is borderless desktop fullscreen rather than an
         * exclusive display-mode switch.
         * @return false when no compatible engine-owned window is available.
         */
        bool SetWindowMode(WindowMode mode);

        /** Returns the active engine window presentation mode. */
        WindowMode GetWindowMode() const;

        /**
         * @brief Enters or exits borderless desktop fullscreen mode.
         * @return false when the window mode could not be changed.
         */
        bool SetFullscreen(bool fullscreen);

        /** Returns whether the engine window is in borderless fullscreen. */
        bool IsFullscreen() const;

        /**
         * Requests alpha-composited presentation at the next safe frame
         * boundary. Calls made from Application::OnUpdate happen after image
         * acquisition and therefore never mutate the current frame's
         * swapchain. Use GetTransparentPresentationState() to observe commit
         * or failure before changing scene alpha policy.
         */
        TransparentPresentationRequestResult
        RequestTransparentPresentation(bool enabled);

        /** Returns the requested and physically committed presentation state. */
        TransparentPresentationState
        GetTransparentPresentationState() const {
            return transparent_presentation_state_;
        }

        /**
         * @brief Captures the next presented frame as PNG, JPEG, or BMP.
         *
         * Intended for visual tests, screenshots, and documentation tooling.
         * The output format is selected from `.png`, `.jpg`/`.jpeg`, or
         * `.bmp`. output_path is UTF-8 on every platform, including Windows;
         * non-ASCII parent directories and filenames are preserved. The
         * capture stalls the GPU on the requested frame.
         */
        void RequestScreenshot(std::string output_path);
        /** Save one clean offscreen forward-perspective exposure. Neither the visible
         * camera nor the preview post chain changes. Uses the screenshot slot and UTF-8 path.
         * An unsupported optical path falls back to the displayed frame before exposure.
         * Readback or filesystem failures during an optical exposure leave it unpublished. */
        bool RequestStillPhoto(std::string output_path, const StillPhotoSettings &settings);
        const auto &PendingStillPhoto() const { return pending_still_photo_; }

        /** Request the next ordinary rendered frame, optionally through the
         * still-photo lens. Call on the engine thread before rendering.
         * Returns zero on invalid settings, conflicting paths or a full queue.
         * Four requests can be outstanding, including at most one optical and
         * two displayed-frame requests per frame. Unsupported optics fall
         * back to the displayed frame before exposure. Unsupported deferred
         * copies use a synchronous read of that same frame. A ticket never
         * retries a failed read on a later frame. Paths are UTF-8.
         * Do not mix with legacy requests for the same frame. */
        uint64_t RequestFrameCapture(std::string output_path,
            std::optional<StillPhotoSettings> optics = std::nullopt);
        /** Engine thread only. Keeps the last 32 completed tickets. */
        FrameCaptureStatus GetFrameCaptureStatus(uint64_t ticket) const;

        /**
         * @brief Returns true while the main loop is active.
         */
        bool IsRunning() const { return running_; }

        /**
         * @brief Returns true after application or window shutdown is requested.
         */
        bool IsShutdownRequested() const { return shutdown_requested_; }

        /**
         * @brief Changes the independent CPU-side frame-rate limit at runtime.
         *
         * @param frames_per_second Positive frames per second, or zero to
         * disable the limit. Non-finite and negative values are normalized to
         * zero. Presentation policy remains independent of this setting.
         */
        void SetFrameRateLimit(double frames_per_second);

        /**
         * @brief Returns the current CPU-side frame-rate limit.
         * @return Frames per second, or zero when no explicit limit is active.
         */
        double GetFrameRateLimit() const;

        /**
         * Requests event-only ticks while preserving the last visible frame.
         *
         * Call from the application/event thread. The next frame boundary
         * pumps input/window events and OnSuspendedTick at a 50 ms cadence,
         * without simulation, audio update, GPU acquire/submit or Present.
         * An already-acquired frame completes normally. Resume from a tray
         * command or OnSuspendedTick; frame time is reset to avoid a dt jump.
         * The application remains responsible for pausing/fading audio voices.
         */
        void SetRenderingPaused(bool paused) { rendering_paused_ = paused; }
        /** Returns the application's explicit event-only pause request. */
        bool IsRenderingPaused() const { return rendering_paused_; }

        /**
         * @brief Enables or disables engine-managed directional shadows.
         *
         * Disabled shadows retain valid shader bindings, including at startup.
         * The full cascade atlas and caster pipelines are created when enabled.
         * The first directional light and the active Scene camera are used.
         * @return false if shadow resources could not be created.
         */
        bool SetCascadedShadowsEnabled(bool enabled);

        /** Returns whether engine-managed cascaded shadows are enabled. */
        bool AreCascadedShadowsEnabled() const;

        /**
         * @brief Replaces the cascaded-shadow settings.
         *
         * GPU resources are recreated when necessary, so this method may
         * synchronize with the renderer when called after initialization.
         * @return false if updated resources could not be created.
         */
        bool SetCascadedShadowConfig(const CascadedShadowConfig& config);

        /** Returns the current engine-managed cascaded-shadow settings. */
        const CascadedShadowConfig& GetCascadedShadowConfig() const;
        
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
        
        /** Returns the active runtime World, or nullptr before initialization. */
        World* GetWorld() { return world_.get(); }
        /** Returns the active runtime World, or nullptr before initialization. */
        const World* GetWorld() const { return world_.get(); }

        /** @brief Gets the active World's Scene. */
        Scene* GetScene() {
            return world_ ? world_->GetScene() : nullptr;
        }

        /**
         * @brief Gets the window.
         */
        IWindow* GetWindow() const { return window_.get(); }
        /** Returns the engine event bus, or nullptr before initialization. */
        EventBus* GetEventBus() const { return event_bus_.get(); }
        /** Returns the input system, or nullptr before initialization. */
        InputSystem* GetInputSystem() const { return input_system_.get(); }
        /** Returns the optional physics world, or nullptr when disabled. */
        PhysicsWorld* GetPhysicsWorld() const {
            return world_ ? world_->GetPhysicsWorld() : nullptr;
        }
        /**
         * @brief Pauses or resumes automatic per-frame physics simulation.
         */
        void SetPhysicsPaused(bool paused);
        /** Returns whether automatic physics simulation is paused. */
        bool IsPhysicsPaused() const {
            return world_ && world_->IsPhysicsPaused();
        }
        /**
         * @brief Runs one fixed physics step on the next frame.
         */
        void StepPhysicsOnce();
        /** Returns the optional audio system, or nullptr when disabled. */
        AudioSystem* GetAudioSystem() const { return audio_system_.get(); }
        /** Returns optional performance statistics, or nullptr when disabled. */
        PerformanceStats* GetPerformanceStats() const {
            return performance_stats_.get();
        }
        /** Returns the engine-owned CPU memory system. */
        MemorySystem* GetMemorySystem() const { return memory_system_.get(); }
        /** Returns the engine localization registry. */
        Localization* GetLocalization() { return &localization_; }
        /** Returns the engine localization registry. */
        const Localization* GetLocalization() const {
            return &localization_;
        }
        /** Returns discovered runtime paths, or nullptr before initialization. */
        const RuntimePaths* GetRuntimePaths() const {
            return runtime_paths_.get();
        }
        /** Returns the logical resource locator, or nullptr before initialization. */
        ResourceLocator* GetResourceLocator() const {
            return resource_locator_.get();
        }
        /** Returns the resource loader, or nullptr before initialization. */
        ResourceManager* GetResourceManager() const {
            return resource_manager_.get();
        }
        /** Returns renderer-facing asset helpers, or nullptr before initialization. */
        RenderAssetManager* GetRenderAssets() const {
            return render_assets_.get();
        }
        /** Updates render-thread scheduling settings at runtime. */
        void SetRenderThreadingConfig(RenderThreadingConfig config) {
            config_.render_threading = config;
            if (renderer_) {
                renderer_->SetRenderThreadingConfig(std::move(config));
            }
        }
        /** Returns the active render-thread scheduling settings. */
        RenderThreadingConfig GetRenderThreadingConfig() const {
            return renderer_ ? renderer_->GetRenderThreadingConfig()
                             : config_.render_threading;
        }
        /** Convenience toggle for render-thread worker recording. */
        void SetMultithreadedRenderingEnabled(bool enabled) {
            config_.render_threading.enabled = enabled;
            if (renderer_) {
                renderer_->SetMultithreadedRenderingEnabled(enabled);
            }
        }
        /** Returns whether multithreaded rendering is enabled. */
        bool IsMultithreadedRenderingEnabled() const {
            return renderer_ ?
                renderer_->IsMultithreadedRenderingEnabled() :
                config_.render_threading.enabled;
        }
        /** Returns statistics from the most recently completed render frame. */
        RenderThreadingStats GetRenderThreadingStats() const {
            return renderer_ ? renderer_->GetRenderThreadingStats()
                             : RenderThreadingStats{};
        }
        /** Returns the optional development ToolUI interface. */
        ToolUI* GetToolUI() const;
        /** Returns the optional runtime overlay interface. */
        OverlayUI* GetOverlayUI() const;
        /** Returns the current UI keyboard/mouse capture state. */
        InputCaptureState GetInputCaptureState() const;
        /** Returns whether UI currently captures keyboard actions. */
        bool IsKeyboardInputCaptured() const;
        /** Returns whether UI currently captures mouse actions. */
        bool IsMouseInputCaptured() const;
        /** Returns the current frame-in-flight slot index. */
        uint32_t GetCurrentFrameIndex() const { return current_frame_; }
        /** Returns the number of allocated frame-in-flight slots. */
        uint32_t GetFramesInFlight() const {
            return static_cast<uint32_t>(command_buffers_.size());
        }

        /** Loads a supported model file and returns its single Scene root. */
        ModelLoadResult LoadModel(
            const std::string& path,
            const ModelLoadOptions& options = {});

        /**
         * @brief Loads an HDR/EXR environment, applies it to the scene, and
         * optionally creates a renderable skybox node.
         */
        bool LoadEnvironmentMap(
            const std::string& path, uint32_t cube_face_size = 512,
            float intensity = 1.0f, bool create_skybox = true,
            SceneNode** out_skybox = nullptr);

        /**
         * @brief Creates a fullscreen-triangle skybox node for a cube texture.
         */
        SceneNode* CreateSkybox(
            TextureHandle skybox, float intensity = 1.0f,
            const std::string& name = "skybox");
        
        /** Registers the one-shot external-cover handoff callback. */
        void SetFirstPresentHandoffCallback(
            FirstPresentHandoffCallback callback) {
            first_present_handoff_callback_ = std::move(callback);
        }
    private:
        struct FrameRunContext;

        void RunApplication(Application* application);
        bool TickApplication(Application* application);
        void RunWebFrameLoop(Application* application);
        void RunPacedFrameLoop(Application* application);
        bool StartRunningApplication(Application* application);
        bool TickHiddenWindow();
        void StopRunningApplication();

        /**
         * @brief Creates synchronization objects for frame management.
         */
        bool CreateSyncObjects();
        bool InitializeRuntimeServices(const EngineConfig& config);
        bool InitializeRuntimeEnvironment(const EngineConfig& config);
        bool ValidateGraphicsBackend(const EngineConfig& config);
        bool InitializeCoreSystems(const EngineConfig& config);
        bool ValidateRevealConfiguration(
            const EngineConfig& config, EngineInitializationResult* failure);
        void PrepareInitialPresentationState(const EngineConfig& config);
        bool InitializeSubsystems(const EngineConfig& config,
                                  EngineInitializationResult* failure);
        bool InitializeWindow(const EngineConfig& config);
        WindowConfig BuildWindowConfig(const EngineConfig& config);
        void InstallWindowCallbacks();
        void InstallFrameWindowCallbacks();
        void InstallInputForwardingCallbacks();
        bool InitializeGraphics(const EngineConfig& config);
        bool InitializeGraphicsDevice(const EngineConfig& config);
        bool InitializeSwapchain(const EngineConfig& config,
                                  SwapchainConfig* out_config);
        bool ApplyDeferredFirstPresentWindowState();
        void CancelPendingFirstPresentPresentation(const char* context);
        bool InitializeUserInterfaces(const EngineConfig& config);
        bool InitializeToolUiBackend(const EngineConfig& config);
        bool InitializeOverlayRenderer();
        void InstallUiLateRenderGraphCallback();
        bool FinalizeInitialization();
        EngineInitializationResult
        FailInitialization(EngineInitializationStage stage,
                           std::string message);
        bool InitializeCascadedShadows(bool enabled, const CascadedShadowConfig &config);
        void QueueFramebufferResize(int width, int height);
        bool ApplyPendingPresentationChanges();
        bool HandleSwapchainReconfigureFailure(uint64_t packed_extent,
                                                 uint64_t transparency_generation,
                                                 uint32_t width, uint32_t height);
        bool IsSupportedModelPath(const std::string& path,
                                  std::string* error) const;
        ShaderHandle ResolveModelShader(const ModelLoadOptions& options,
                                       const std::string& path,
                                       std::string* error) const;
        bool InstantiateModelAsset(Scene* target_scene, const std::string& path,
                                   const ModelLoadOptions& options,
                                   ModelLoadResult* result);
        bool ConfigureModelRoot(Scene* target_scene,
                                const ModelLoadOptions& options,
                                const std::string& path,
                                ModelLoadResult* result);
        bool RefreshSwapchainDependents();
        bool RollbackRejectedTransparency(uint64_t packed_extent,
                                          uint64_t transparency_generation);
        
        /**
         * @brief Cleans up synchronization objects.
         */
        void CleanupSyncObjects();
        void DrainGpuAndStopApplication();
        void ShutdownFrontendServices();
        void ShutdownContentAndRenderer();
        void ShutdownGraphicsDevices();

    private:
        EngineConfig config_;
        EngineState state_ = EngineState::Created;
        std::unique_ptr<IWindow> window_;
        std::unique_ptr<EventBus> event_bus_;
        std::unique_ptr<InputSystem> input_system_;
        std::unique_ptr<AudioSystem> audio_system_;
        std::unique_ptr<World> world_;
        std::unique_ptr<MemorySystem> memory_system_;
        std::unique_ptr<PerformanceStats> performance_stats_;
        std::unique_ptr<IRHIDevice> rhi_device_;
        std::unique_ptr<IRHISwapchain> swapchain_;
        SwapchainConfig swapchain_config_;
        std::unique_ptr<IRenderer> renderer_;
        Renderer* renderer_impl_ = nullptr;
        std::unique_ptr<RuntimePaths> runtime_paths_;
        std::unique_ptr<ResourceLocator> resource_locator_;
        std::unique_ptr<ResourceManager> resource_manager_;
        std::unique_ptr<RenderAssetManager> render_assets_;
        std::unique_ptr<CascadedShadowMap> cascaded_shadows_;
        bool cascaded_shadows_ready_for_frame_ = false;
        Application* application_ = nullptr;
        bool application_started_ = false;
        FirstPresentHandoffCallback first_present_handoff_callback_;
        std::unique_ptr<ToolUIBackend> tool_ui_backend_;
        std::unique_ptr<OverlayRenderer> overlay_renderer_;
        Localization localization_;
        
        // Frame management (managed by Engine, not Swapchain)
        uint32_t current_frame_ = 0;
        float elapsed_time_ = 0.0f;
        float next_performance_memory_sample_time_ = 0.0f;
        std::atomic<double> frame_rate_limit_{0.0};
        std::atomic<uint64_t> pending_framebuffer_resize_{0};
        TransparentPresentationState transparent_presentation_state_;
        bool running_ = false;
        bool shutdown_requested_ = false;
        bool rendering_paused_ = false;
        bool display_off_suspended_ = false;
        bool window_reveal_after_first_present_pending_ = false;
        bool window_external_cover_visible_frame_pending_ = false;
        bool window_external_cover_visible_frame_rendered_ = false;
        bool first_frame_after_suspension_ = true;
        std::string screenshot_request_path_;
        std::unique_ptr<tooling::FrameCaptureQueue> frame_captures_;
        std::chrono::high_resolution_clock::time_point tick_last_time_{};
        // Instance-local platform invocation IDs, independent of frame fences.
        uint64_t platform_event_diagnostic_sequence_ = 0;
        std::vector<std::unique_ptr<IRHICommandBuffer>> command_buffers_;
        IRHICommandQueue* graphics_queue_ = nullptr;
        std::unique_ptr<IRHITimelineFence> frame_fence_;
        std::vector<uint64_t> frame_fence_values_;
        std::vector<std::chrono::high_resolution_clock::time_point>
            frame_submission_times_;
        std::chrono::high_resolution_clock::time_point
            last_frame_slot_stall_warning_{};
        uint64_t severe_frame_slot_stall_count_ = 0;
        uint64_t next_frame_fence_value_ = 1;
        std::unique_ptr<detail::GpuFrameTrace> gpu_frame_trace_;
        uint64_t gpu_frame_trace_generation_ = 0;
        std::optional<StillPhotoSettings> pending_still_photo_;
    };
}
