#pragma once

#include "leisure/input/input_events.h"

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
     * @brief Abstract interface for window management.
     * 
     * Provides a platform-independent abstraction for:
     * - Window creation and destruction
     * - Event handling (close, resize, etc.)
     * - Platform-specific surface creation support
     * - Input event framework
     * 
     * Platform-specific implementations should inherit from this interface.
     */
    class IWindow {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IWindow() = default;

        /**
         * @brief Initializes the window and creates the underlying platform window.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        virtual bool Initialize() = 0;

        /**
         * @brief Processes window events and checks for close requests.
         * 
         * @return true if window should remain open, false if close requested.
         */
        virtual bool Update() = 0;

        /**
         * @brief Swaps the front and back buffers.
         */
        virtual void SwapBuffers() = 0;

        /**
         * @brief Checks if the window has been requested to close.
         * 
         * @return true if close requested, false otherwise.
         */
        virtual bool ShouldClose() const = 0;
        virtual void RequestClose() = 0;

        /**
         * @brief Gets the drawable framebuffer width in pixels.
         *
         * Kept for compatibility with existing code. Prefer
         * GetFramebufferWidth() for new rendering code.
         */
        virtual int GetWidth() const = 0;

        /**
         * @brief Gets the drawable framebuffer height in pixels.
         *
         * Kept for compatibility with existing code. Prefer
         * GetFramebufferHeight() for new rendering code.
         */
        virtual int GetHeight() const = 0;

        /**
         * @brief Gets the drawable framebuffer width in pixels.
         */
        virtual int GetFramebufferWidth() const = 0;

        /**
         * @brief Gets the drawable framebuffer height in pixels.
         */
        virtual int GetFramebufferHeight() const = 0;

        /**
         * @brief Gets the window content width in input-coordinate units.
         */
        virtual int GetContentWidth() const = 0;

        /**
         * @brief Gets the window content height in input-coordinate units.
         */
        virtual int GetContentHeight() const = 0;

        /**
         * @brief Sets the callback for window resize events.
         * 
         * @param callback Function called when window is resized.
         */
        virtual void SetResizeCallback(std::function<void(int, int)> callback) = 0;

        /**
         * @brief Sets the callback for window close events.
         *
         * @param callback Function called when close is requested. Return true
         * to accept the close request, or false to keep the window open.
         */
        virtual void SetCloseCallback(std::function<bool()> callback) = 0;

        virtual void SetKeyCallback(
            std::function<void(const KeyEvent&)> callback) = 0;
        virtual void SetMouseButtonCallback(
            std::function<void(const MouseButtonEvent&)> callback) = 0;
        virtual void SetMouseMoveCallback(
            std::function<void(const MouseMoveEvent&)> callback) = 0;
        virtual void SetMouseScrollCallback(
            std::function<void(const MouseScrollEvent&)> callback) = 0;

        /**
         * @brief Gets the native window handle for engine backend integration.
         */
        virtual void* GetNativeWindow() const = 0;

    protected:
        IWindow() = default;
    };

    /**
     * @brief Factory function to create a platform-specific window instance.
     * 
     * @param config Window configuration parameters.
     * @return std::unique_ptr<IWindow> Platform-specific window implementation.
     */
    std::unique_ptr<IWindow> CreateWindow(const WindowConfig& config);
}
