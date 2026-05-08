#pragma once

#include <string>
#include <functional>
#include <memory>

namespace leisure {
    /**
     * @brief Window configuration structure.
     */
    struct WindowConfig {
        std::string title = "Leisure Engine";
        int width = 1280;
        int height = 720;
        bool resizable = true;
        bool vsync = true;
    };

    /**
     * @brief Window class that encapsulates platform-specific window management.
     * 
     * Provides a cross-platform window abstraction with support for:
     * - Window creation and destruction
     * - Event handling (close, resize, etc.)
     * - Vulkan surface creation
     * - Input event framework
     * 
     * Implementation details are hidden using Pimpl idiom.
     */
    class Window {
    public:
        /**
         * @brief Constructs a Window object.
         * 
         * @param config Window configuration parameters.
         */
        explicit Window(const WindowConfig& config);

        /**
         * @brief Destroys the Window object and cleans up resources.
         */
        ~Window();

        /**
         * @brief Initializes the window and creates the underlying platform window.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize();

        /**
         * @brief Processes window events and checks for close requests.
         * 
         * @return true if window should remain open, false if close requested.
         */
        bool Update();

        /**
         * @brief Swaps the front and back buffers.
         */
        void SwapBuffers();

        /**
         * @brief Checks if the window has been requested to close.
         * 
         * @return true if close requested, false otherwise.
         */
        bool ShouldClose() const;

        /**
         * @brief Gets the window width.
         * 
         * @return int current window width in pixels.
         */
        int GetWidth() const;

        /**
         * @brief Gets the window height.
         * 
         * @return int current window height in pixels.
         */
        int GetHeight() const;

        /**
         * @brief Sets the callback for window resize events.
         * 
         * @param callback Function called when window is resized.
         */
        void SetResizeCallback(std::function<void(int, int)> callback);

        /**
         * @brief Sets the callback for window close events.
         * 
         * @param callback Function called when window is closed.
         */
        void SetCloseCallback(std::function<void()> callback);

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
