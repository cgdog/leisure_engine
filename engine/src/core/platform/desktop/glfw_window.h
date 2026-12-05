#pragma once

#include "leisure/core/window.h"
#include <memory>

namespace leisure {
    /**
     * @brief GLFW-based window implementation for desktop platforms.
     * 
     * Implements IWindow interface using GLFW library.
     * Suitable for Windows, macOS, and Linux desktop platforms.
     */
    class GLFWWindow : public IWindow {
    public:
        /**
         * @brief Constructs a GLFWWindow object.
         * 
         * @param config Window configuration parameters.
         */
        explicit GLFWWindow(const WindowConfig& config);

        /**
         * @brief Destroys the GLFWWindow object and cleans up resources.
         */
        ~GLFWWindow() override;

        /**
         * @brief Initializes the window and creates the GLFW window.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize() override;

        /**
         * @brief Processes window events and checks for close requests.
         * 
         * @return true if window should remain open, false if close requested.
         */
        bool Update() override;

        /**
         * @brief Swaps the front and back buffers.
         */
        void SwapBuffers() override;

        /**
         * @brief Checks if the window has been requested to close.
         * 
         * @return true if close requested, false otherwise.
         */
        bool ShouldClose() const override;
        void RequestClose() override;

        /**
         * @brief Gets the window width.
         * 
         * @return int current window width in pixels.
         */
        int GetWidth() const override;

        /**
         * @brief Gets the window height.
         * 
         * @return int current window height in pixels.
         */
        int GetHeight() const override;
        int GetFramebufferWidth() const override;
        int GetFramebufferHeight() const override;
        int GetContentWidth() const override;
        int GetContentHeight() const override;
        bool SetTitle(std::string_view title) override;
        bool SetWindowMode(WindowMode mode) override;
        WindowMode GetWindowMode() const override;
        bool SetDecorated(bool decorated) override;
        bool IsDecorated() const override;
        bool SetAlwaysOnTop(bool always_on_top) override;
        bool IsAlwaysOnTop() const override;
        bool SetMousePassthrough(bool passthrough) override;
        bool IsMousePassthrough() const override;
        bool SetActivationPolicy(WindowActivationPolicy policy) override;
        WindowActivationPolicy GetActivationPolicy() const override;
        std::optional<WindowBounds> GetBounds() const override;
        bool SetBounds(const WindowBounds& bounds) override;
        std::vector<DisplayInfo> GetDisplays() const override;
        bool SetVisible(bool visible) override;
        bool PrepareFirstPresentReveal() override;
        FirstPresentRevealArmResult ArmFirstPresentReveal() override;
        bool RevealAfterFirstPresent() override;
        bool AdoptStartupTopmostLease() override;
        bool HasStartupTopmostLease() const override;
        bool CancelFirstPresentReveal() override;
        bool IsVisible() const override;
        bool IsMinimized() const override;
        std::optional<SessionDisplayState>
        QuerySessionDisplayState() const override;
        bool SetCursorCaptured(bool captured) override;
        bool IsCursorCaptured() const override;
        bool SetTransparent(bool transparent) override;
        bool IsTransparent() const override;
        bool SetDesktopIntegration(DesktopIntegrationMode mode) override;
        DesktopIntegrationMode GetDesktopIntegration() const override;
        bool SetDesktopBackgroundExtent(DesktopBackgroundExtent extent) override;
        DesktopBackgroundExtent GetDesktopBackgroundExtent() const override;
        bool SetTrayIcon(const TrayIconConfig& config) override;
        std::optional<UserAttentionState>
        QueryUserAttentionState() const override;
        std::optional<SystemPowerStatus>
        QuerySystemPowerStatus() const override;

        /**
         * @brief Sets the callback for window resize events.
         * 
         * @param callback Function called when window is resized.
         */
        void SetResizeCallback(std::function<void(int, int)> callback) override;

        /**
         * @brief Sets the callback for window close events.
         *
         * @param callback Function called when close is requested. Return true
         * to accept the close request, or false to keep the window open.
         */
        void SetCloseCallback(std::function<bool()> callback) override;
        void SetKeyCallback(std::function<void(const KeyEvent&)> callback) override;
        void SetMouseButtonCallback(
            std::function<void(const MouseButtonEvent&)> callback) override;
        void SetMouseMoveCallback(
            std::function<void(const MouseMoveEvent&)> callback) override;
        void SetMouseScrollCallback(
            std::function<void(const MouseScrollEvent&)> callback) override;
        void SetTextInputCallback(
            std::function<void(const TextInputEvent&)> callback) override;
        void SetTextCompositionCallback(
            std::function<void(const TextCompositionEvent&)> callback) override;
        void SetTextInputArea(
            std::optional<TextInputArea> area) override;
        void SetTextInputActive(bool active) override;
        std::optional<std::string> GetClipboardText() const override;
        bool SetClipboardText(std::string_view text) override;

        /**
         * @brief Gets the native window handle for engine backend integration.
         */
        WindowNativeHandle GetNativeHandle() const override;
        void* GetNativeWindow() const override;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
} // namespace leisure
