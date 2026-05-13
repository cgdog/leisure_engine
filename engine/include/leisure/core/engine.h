#pragma once

#include "leisure/core/window.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/render/renderer.h"
#include <memory>

namespace leisure {
    /**
     * @brief Main engine class that manages the application lifecycle.
     */
    class Engine {
    public:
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
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize();

        /**
         * @brief Runs the main engine loop.
         */
        void Run();

    private:
        std::unique_ptr<IWindow> window_;
        std::unique_ptr<IRHIDevice> rhi_device_;
        std::unique_ptr<IRHISwapchain> swapchain_;
        std::unique_ptr<IRenderer> renderer_;
    };
}
