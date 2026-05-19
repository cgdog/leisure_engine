#pragma once

#include "leisure/core/window.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/render/renderer.h"
#include <memory>
#include <string>

namespace leisure {
    /**
     * @brief Engine configuration.
     */
    struct EngineConfig {
        std::string window_title = "Leisure Engine";
        uint32_t window_width = 1280;
        uint32_t window_height = 720;
        bool vsync = true;
        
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
         * Called after renderer clears the screen, before command buffer submission.
         * 
         * @param command_buffer Command buffer to record rendering commands.
         * @param image_index Current swapchain image index.
         */
        using RenderCallback = std::function<void(IRHICommandBuffer* command_buffer, uint32_t image_index)>;
        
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
         * @brief Sets a render callback to be called each frame.
         * 
         * The callback is invoked after the renderer clears the screen but before
         * the command buffer is submitted. This allows application code to add
         * custom rendering commands.
         * 
         * @param callback Function to call each frame. Pass nullptr to clear.
         */
        void SetRenderCallback(RenderCallback callback) { render_callback_ = std::move(callback); }

    private:
        EngineConfig config_;
        std::unique_ptr<IWindow> window_;
        std::unique_ptr<IRHIDevice> rhi_device_;
        std::unique_ptr<IRHISwapchain> swapchain_;
        std::unique_ptr<IRenderer> renderer_;
        RenderCallback render_callback_;  // Application render callback

    };
}
