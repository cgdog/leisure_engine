#pragma once

#include "leisure/input/input_events.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace leisure {
    /** Runtime presentation mode for an engine-owned desktop window. */
    enum class WindowMode {
        Windowed,
        BorderlessFullscreen,
    };

    /** Windows shell integration mode. Unsupported platforms return false. */
    enum class DesktopIntegrationMode { Normal, DesktopBackground };

    /** Whether showing or repositioning a window may activate it. */
    enum class WindowActivationPolicy {
        /** Ordinary application window activation behavior. */
        Normal,
        /** Passive overlay behavior that must not take keyboard focus. */
        NeverActivate,
    };

    /**
     * Content-area bounds in virtual-desktop logical coordinates.
     *
     * Positions may be negative on displays arranged left or above the
     * primary display. Width and height use the same logical units as
     * GetContentWidth() and GetContentHeight().
     */
    struct WindowBounds {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;

        friend bool operator==(const WindowBounds&,
                               const WindowBounds&) = default;
    };

    /** Backend-neutral description of one connected desktop display. */
    struct DisplayInfo {
        /** Platform-provided display identity suitable for saved preference. */
        std::string id;
        /** Human-readable display name. */
        std::string name;
        /** Full display bounds in virtual-desktop logical coordinates. */
        WindowBounds bounds;
        /** Usable bounds excluding taskbars and other reserved app bars. */
        WindowBounds work_area;
        /** Horizontal content scale relative to 96-DPI logical coordinates. */
        float content_scale_x = 1.0f;
        /** Vertical content scale relative to 96-DPI logical coordinates. */
        float content_scale_y = 1.0f;
        /** True for the desktop's primary display. */
        bool primary = false;

        friend bool operator==(const DisplayInfo&, const DisplayInfo&) =
            default;
    };

    /** User-attention state reported by the desktop environment. */
    enum class UserAttentionState {
        /** Notifications and passive overlays are currently acceptable. */
        Available,
        /** The user is busy or the shell has entered quiet time. */
        Busy,
        /** A presentation is currently active. */
        Presentation,
        /** A full-screen application is currently active. */
        FullscreenApplication,
        /** The user is not present at the desktop. */
        NotPresent,
    };

    /** Current system power source and battery-saving state. */
    struct SystemPowerStatus {
        /** True when external/AC power is connected. */
        bool external_power = false;
        /** True when the platform reports a usable battery. */
        bool battery_present = false;
        /** Remaining battery percentage, or -1 when unavailable. */
        int battery_percent = -1;
        /** True when the operating system's battery saver is active. */
        bool battery_saver = false;
        /** True when the platform reports low or critical battery charge. */
        bool low_battery = false;

        friend bool operator==(const SystemPowerStatus&,
                               const SystemPowerStatus&) = default;
    };

    /** Kind of one notification-area context-menu row. */
    enum class TrayMenuItemType {
        /** Invokes command_callback with the row's stable command id. */
        Command,
        /** Non-interactive visual separator. */
        Separator,
    };

    /** One data-driven notification-area context-menu row. */
    struct TrayMenuItem {
        /** Stable non-zero command identifier for Command rows. */
        uint32_t id = 0;
        /** UTF-8 menu label. */
        std::string label;
        /** Whether the command can currently be selected. */
        bool enabled = true;
        /** Whether the command displays a checked state. */
        bool checked = false;
        /** Row kind. */
        TrayMenuItemType type = TrayMenuItemType::Command;
    };

    struct TrayIconConfig {
        bool visible = false;
        std::string tooltip;
        /**
         * Optional data-driven context menu.
         *
         * When empty, the legacy show/hide, desktop-background, and exit
         * menu below is retained.
         */
        std::vector<TrayMenuItem> menu_items;
        /** Called on the window event thread for data-driven commands. */
        std::function<void(uint32_t)> command_callback;
        /**
         * Optional data-driven command invoked by primary tray activation.
         *
         * Zero preserves the legacy show-and-focus behavior.
         */
        uint32_t primary_command_id = 0;
        /** Menu label used when the window is currently hidden. */
        std::string show_label = "Show";
        /** Menu label used when the window is currently visible. */
        std::string hide_label = "Hide";
        /** Menu label that attaches the window behind desktop icons. */
        std::string use_desktop_background_label =
            "Use as desktop background";
        /** Menu label that returns the window from the desktop background. */
        std::string leave_desktop_background_label =
            "Leave desktop background";
        /** Menu label that exits the application. */
        std::string exit_label = "Exit";
    };

    /** Platform family represented by a native window/surface handle. */
    enum class WindowNativeHandleType {
        Unknown,
        GLFW,
        /** Non-owning CAMetalLayer supplied by a macOS host. */
        MacOSMetalLayer,
    };

    /**
     * @brief Window configuration structure.
     */
    struct WindowConfig {
        /** Initial window title. */
        std::string title = "Leisure Engine";
        /** Initial content width in logical window units. */
        int width = 1280;
        /** Initial content height in logical window units. */
        int height = 720;
        /** Whether an owned native window is shown immediately after creation. */
        bool visible = true;
        /** Allows the user to resize the window. */
        bool resizable = true;
        /** Initial desktop presentation mode. */
        WindowMode mode = WindowMode::Windowed;
        bool decorated = true;
        /** Initial logical transparency state. */
        bool transparent = false;
        /** Requests an alpha-capable native framebuffer independently of the
         * initial logical transparency state. */
        bool transparent_framebuffer = false;
        bool always_on_top = false;
        bool mouse_passthrough = false;
        /** Initial focus/activation policy. */
        WindowActivationPolicy activation_policy =
            WindowActivationPolicy::Normal;
        DesktopIntegrationMode desktop_integration =
            DesktopIntegrationMode::Normal;
        TrayIconConfig tray_icon{};
        /** Optional externally owned presentation surface. */
        WindowNativeHandleType external_surface_type =
            WindowNativeHandleType::Unknown;
        void* external_surface = nullptr;
    };

    /** Type-tagged, non-owning native window handle. */
    struct WindowNativeHandle {
        /** Platform family of handle. */
        WindowNativeHandleType type = WindowNativeHandleType::Unknown;
        /** Opaque platform window pointer. */
        void* handle = nullptr;

        /** Returns true when both the type and native pointer are present. */
        bool IsValid() const {
            return type != WindowNativeHandleType::Unknown && handle != nullptr;
        }
    };

    /**
     * Client-coordinate rectangle used to place native text-input UI.
     *
     * The rectangle encloses the active editor line and cursor_offset is the
     * horizontal insertion point measured from x. Platform hosts use this to
     * keep IME composition and candidate windows beside the rendered caret.
     */
    struct TextInputArea {
        int x = 0;
        int y = 0;
        int width = 1;
        int height = 1;
        int cursor_offset = 0;

        friend bool operator==(const TextInputArea&,
                               const TextInputArea&) = default;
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
        /** Requests that the platform window close on a subsequent update. */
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

        /** Updates the native window title using UTF-8 text. */
        virtual bool SetTitle(std::string_view title) = 0;
        /** Changes desktop presentation mode while preserving windowed bounds. */
        virtual bool SetWindowMode(WindowMode mode) = 0;
        /** Returns the current desktop presentation mode. */
        virtual WindowMode GetWindowMode() const = 0;
        virtual bool SetDecorated(bool decorated) = 0;
        virtual bool IsDecorated() const = 0;
        virtual bool SetAlwaysOnTop(bool always_on_top) = 0;
        virtual bool IsAlwaysOnTop() const = 0;
        virtual bool SetMousePassthrough(bool passthrough) = 0;
        virtual bool IsMousePassthrough() const = 0;
        /**
         * Changes whether passive window operations may activate the window.
         *
         * NeverActivate is intended for non-interactive desktop overlays.
         */
        virtual bool SetActivationPolicy(WindowActivationPolicy policy) {
            (void)policy;
            return false;
        }
        /** Returns the active window activation policy. */
        virtual WindowActivationPolicy GetActivationPolicy() const {
            return WindowActivationPolicy::Normal;
        }
        /** Returns the current content-area bounds when available. */
        virtual std::optional<WindowBounds> GetBounds() const {
            return std::nullopt;
        }
        /**
         * Sets content-area bounds in virtual-desktop logical coordinates.
         *
         * Desktop-background and borderless-fullscreen hosts may reject this
         * operation.
         */
        virtual bool SetBounds(const WindowBounds& bounds) {
            (void)bounds;
            return false;
        }
        /** Enumerates currently connected desktop displays. */
        virtual std::vector<DisplayInfo> GetDisplays() const { return {}; }
        /** Shows or hides the native window without changing application life. */
        virtual bool SetVisible(bool visible) = 0;
        /** Returns whether the native window is currently visible. */
        virtual bool IsVisible() const = 0;
        /**
         * Returns whether the native window is minimized/iconified.
         *
         * A minimized window can remain logically visible while having no
         * drawable framebuffer. Rendering loops should keep pumping platform
         * events without acquiring or presenting swapchain images until this
         * becomes false again.
         */
        virtual bool IsMinimized() const = 0;

        /** Locks and hides the cursor for relative mouse-look input. */
        virtual bool SetCursorCaptured(bool captured) {
            (void)captured;
            return false;
        }
        /** Returns whether the platform cursor is currently locked. */
        virtual bool IsCursorCaptured() const { return false; }
        /** Enables/disables use of the window's transparent framebuffer. */
        virtual bool SetTransparent(bool transparent) = 0;
        /** Returns whether transparent presentation is currently enabled. */
        virtual bool IsTransparent() const = 0;
        /** Parents the window behind desktop icons on Windows. */
        virtual bool SetDesktopIntegration(DesktopIntegrationMode mode) {
            (void)mode;
            return false;
        }
        virtual DesktopIntegrationMode GetDesktopIntegration() const {
            return DesktopIntegrationMode::Normal;
        }
        /** Adds, updates or removes the application's notification-area icon. */
        virtual bool SetTrayIcon(const TrayIconConfig& config) {
            (void)config;
            return false;
        }
        /**
         * Queries whether the desktop is available for passive attention.
         *
         * Unsupported platforms return std::nullopt.
         */
        virtual std::optional<UserAttentionState>
        QueryUserAttentionState() const {
            return std::nullopt;
        }
        /**
         * Queries the current power source and battery-saving state.
         *
         * Unsupported platforms return std::nullopt.
         */
        virtual std::optional<SystemPowerStatus>
        QuerySystemPowerStatus() const {
            return std::nullopt;
        }
        /** Updates dimensions for an externally hosted surface. */
        virtual bool SetExternalSurfaceSize(int content_width,
                                            int content_height,
                                            int framebuffer_width,
                                            int framebuffer_height) {
            (void)content_width;
            (void)content_height;
            (void)framebuffer_width;
            (void)framebuffer_height;
            return false;
        }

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

        /** Registers the keyboard-event callback. */
        virtual void
        SetKeyCallback(std::function<void(const KeyEvent&)> callback) = 0;
        /** Registers the mouse-button-event callback. */
        virtual void SetMouseButtonCallback(
            std::function<void(const MouseButtonEvent&)> callback) = 0;
        /** Registers the pointer-motion callback. */
        virtual void SetMouseMoveCallback(
            std::function<void(const MouseMoveEvent&)> callback) = 0;
        /** Registers the mouse-wheel or trackpad-scroll callback. */
        virtual void SetMouseScrollCallback(
            std::function<void(const MouseScrollEvent&)> callback) = 0;
        /** Registers the Unicode text-input callback. */
        virtual void SetTextInputCallback(
            std::function<void(const TextInputEvent&)> callback) = 0;
        /** Registers input-method preedit/commit lifecycle notifications. */
        virtual void SetTextCompositionCallback(
            std::function<void(const TextCompositionEvent&)> callback) = 0;
        /**
         * Updates the active editor rectangle for native text-input UI.
         *
         * Passing std::nullopt clears the active area and restores the
         * platform input method's default placement policy.
         */
        virtual void SetTextInputArea(
            std::optional<TextInputArea> area) = 0;
        /** Starts or stops platform text input for the focused editor. */
        virtual void SetTextInputActive(bool active) = 0;

        /**
         * @brief Gets a typed native window handle for backend integration.
         */
        virtual WindowNativeHandle GetNativeHandle() const = 0;

        /**
         * @brief Compatibility path for legacy callers.
         *
         * Prefer GetNativeHandle() so backend code can validate the platform
         * handle kind before casting it.
         */
        virtual void* GetNativeWindow() const {
            return GetNativeHandle().handle;
        }

    protected:
        IWindow() = default;
    };

    /**
     * @brief Factory function to create a platform-specific window instance.
     * 
     * @param config Window configuration parameters.
     * @return std::unique_ptr<IWindow> Platform-specific window implementation.
     */
    std::unique_ptr<IWindow> CreatePlatformWindow(const WindowConfig& config);
} // namespace leisure
