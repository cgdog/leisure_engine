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
    /** Last known display state of the current user session, not a monitor,
     * window visibility/focus, lock-screen state or a power-plan setting. */
    enum class SessionDisplayState { On, Dimmed, Off };

    /** Runtime presentation mode for an engine-owned desktop window. */
    enum class WindowMode {
        Windowed,
        BorderlessFullscreen,
    };

    /** Native staging strategy used by a first-present window reveal. */
    enum class FirstPresentRevealMode {
        /** Use the platform's validated default staging strategy. */
        PlatformDefault,
        /**
         * Windows-only: keep the owned window hidden during creation, then
         * show it without activation beneath an application-owned opaque
         * cover. The cover remains until a later, fully rendered Present
         * succeeds. Engine-owned non-Windows windows reject this mode;
         * externally hosted surfaces ignore it.
         */
        ExternalOpaqueCover,
    };

    /** Result of arming a staged first-present native exposure. */
    enum class FirstPresentRevealArmResult {
        /** Native exposure is armed and the next fresh Present may commit. */
        Succeeded,
        /** The failed exposure was physically re-hidden and may be retried
         * after another successful warm-up Present. */
        RetryableFailure,
        /** Native rollback could not be verified; startup must fail closed. */
        FatalFailure,
    };

    /** Outcome of an application-owned external-cover handoff. */
    enum class FirstPresentHandoffResult {
        /** The presented main surface replaced the cover successfully. */
        Completed,
        /** The handoff failed, but the opaque cover was restored and verified. */
        CoverRestored,
        /** The cover could not be restored; the main surface was preserved and
         * verified instead. Engine must shut down without hiding it first. */
        MainPreserved,
        /** Recovery could not be verified. Engine must shut down without
         * making an additional visibility transition. */
        Failed,
    };

    /** Windows shell integration mode. Unsupported platforms return false. */
    enum class DesktopIntegrationMode { Normal, DesktopBackground };

    /** Area occupied by a desktop-background window; never changes wallpaper. */
    enum class DesktopBackgroundExtent {
        /** Preserve the legacy behavior of filling the entire shell host. */
        VirtualDesktop,
        /** Cover only the current primary display, including its taskbar area. */
        PrimaryDisplay,
    };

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
        /**
         * With a visible tray icon, title-bar close hides the window by default.
         * False routes close through SetCloseCallback, which may reject it
         * (for example after a failed save) or allow application shutdown.
         */
        bool hide_window_on_close = true;
    };

    /** Platform family represented by a native window/surface handle. */
    enum class WindowNativeHandleType {
        Unknown,
        GLFW,
        /** Non-owning CAMetalLayer supplied by a macOS host. */
        MacOSMetalLayer,
        /** Non-owning, null-terminated CSS selector for an HTML canvas. */
        WebCanvas,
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
        /** Staging strategy used when Engine defers the first reveal. */
        FirstPresentRevealMode first_present_reveal_mode =
            FirstPresentRevealMode::PlatformDefault;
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
        /**
         * Returns the application's persistent always-on-top preference.
         *
         * On Windows this is intentionally distinct from a temporary native
         * topmost state held by an external-cover startup handoff.
         */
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
        /**
         * Prepares a hidden engine-owned window for its first-present reveal.
         *
         * PlatformDefault Windows staging may native-show behind an application
         * DWM cloak. ExternalOpaqueCover stays hidden until a warm-up Present,
         * then Arm shows without activation beneath the application cover; a
         * later freshly rendered Present is committed by Reveal. External
         * surface hosts do not call these operations.
         */
        virtual bool PrepareFirstPresentReveal() { return true; }
        /**
         * Arms the selected native exposure transaction.
         *
         * RetryableFailure guarantees that native hide, compositor flush,
         * and hidden readback all completed while prepared state was retained.
         * FatalFailure means physical rollback could not be verified.
         */
        virtual FirstPresentRevealArmResult ArmFirstPresentReveal() {
            return FirstPresentRevealArmResult::Succeeded;
        }
        /** Commits a successful armed Present; the app may then hand off. */
        virtual bool RevealAfterFirstPresent() { return SetVisible(true); }
        /**
         * Adopts the temporary native topmost state established by an
         * application-owned opaque-cover handoff.
         *
         * The Windows owned-window implementation makes at most one
         * best-effort foreground request for a Normal window. If Windows
         * denies it, the event pump retains and verifies the startup topmost
         * lease without a timeout. The lease is released only after the main
         * window (or an owned root) is confirmed foreground, the application
         * enables persistent always-on-top, or an explicit hide, desktop
         * transition, minimize, or shutdown occurs. NeverActivate never
         * requests focus. Unsupported hosts return false.
         */
        virtual bool AdoptStartupTopmostLease() { return false; }
        /** Returns whether a temporary startup topmost lease is active. */
        virtual bool HasStartupTopmostLease() const { return false; }
        /**
         * Cancels a pending first-present reveal while keeping the window
         * physically hidden. Used by failed initialization and shutdown.
         */
        virtual bool CancelFirstPresentReveal() { return SetVisible(false); }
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
        /**
         * Returns the last valid session display notification. Unknown,
         * unsupported hosts and registration failure return std::nullopt.
         * Windows interactive-session GLFW windows update this cache while
         * polling events; the query never changes power settings or wakes a
         * display. On/Dimmed both mean the display is not explicitly off.
         */
        virtual std::optional<SessionDisplayState>
        QuerySessionDisplayState() const { return std::nullopt; }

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
        /**
         * Parents the window behind desktop icons on Windows.
         *
         * While desktop mode remains selected, Update repairs changed shell
         * hosts without changing an explicit hide or the normal-window bounds
         * restored when leaving this mode. A transient unavailable host keeps
         * the selected mode and is retried by the event pump.
         */
        virtual bool SetDesktopIntegration(DesktopIntegrationMode mode) {
            (void)mode;
            return false;
        }
        virtual DesktopIntegrationMode GetDesktopIntegration() const {
            return DesktopIntegrationMode::Normal;
        }
        /**
         * Selects desktop-background coverage before attaching to the shell.
         *
         * The default is VirtualDesktop. Change it in Normal mode; an active
         * desktop host rejects a different extent to avoid a partial update.
         * PrimaryDisplay follows primary-monitor changes during host recovery.
         * Unsupported hosts reject the request. Does not modify window bounds
         * in Normal mode or alter the user's wallpaper configuration.
         */
        virtual bool SetDesktopBackgroundExtent(DesktopBackgroundExtent extent) {
            (void)extent;
            return false;
        }
        virtual DesktopBackgroundExtent GetDesktopBackgroundExtent() const {
            return DesktopBackgroundExtent::VirtualDesktop;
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
         * Reads plain clipboard text as UTF-8 on the window/event thread.
         * An empty string is a valid empty clipboard. Unsupported hosts,
         * unavailable text formats and read failures return std::nullopt.
         */
        virtual std::optional<std::string> GetClipboardText() const {
            return std::nullopt;
        }
        /**
         * Writes UTF-8 plain text on the window/event thread. Embedded NULs
         * are unsupported; false reports an unsupported host or write failure.
         */
        virtual bool SetClipboardText(std::string_view text) {
            (void)text;
            return false;
        }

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
