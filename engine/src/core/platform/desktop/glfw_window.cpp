#include "glfw_window.h"
#include <GLFW/glfw3.h>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <windows.h>
#include <shellapi.h>
#endif
#include <leisure/core/logger.h>

namespace leisure {
    namespace {
        std::string CodepointToUtf8(uint32_t codepoint) {
            std::string utf8;
            if (codepoint <= 0x7Fu) {
                utf8.push_back(static_cast<char>(codepoint));
            } else if (codepoint <= 0x7FFu) {
                utf8.push_back(static_cast<char>(
                    0xC0u | ((codepoint >> 6u) & 0x1Fu)));
                utf8.push_back(static_cast<char>(
                    0x80u | (codepoint & 0x3Fu)));
            } else if (codepoint >= 0xD800u && codepoint <= 0xDFFFu) {
                return {};
            } else if (codepoint <= 0xFFFFu) {
                utf8.push_back(static_cast<char>(
                    0xE0u | ((codepoint >> 12u) & 0x0Fu)));
                utf8.push_back(static_cast<char>(
                    0x80u | ((codepoint >> 6u) & 0x3Fu)));
                utf8.push_back(static_cast<char>(
                    0x80u | (codepoint & 0x3Fu)));
            } else if (codepoint <= 0x10FFFFu) {
                utf8.push_back(static_cast<char>(
                    0xF0u | ((codepoint >> 18u) & 0x07u)));
                utf8.push_back(static_cast<char>(
                    0x80u | ((codepoint >> 12u) & 0x3Fu)));
                utf8.push_back(static_cast<char>(
                    0x80u | ((codepoint >> 6u) & 0x3Fu)));
                utf8.push_back(static_cast<char>(
                    0x80u | (codepoint & 0x3Fu)));
            }
            return utf8;
        }

        KeyCode ToKeyCode(int key) {
            switch (key) {
            case GLFW_KEY_SPACE:
                return KeyCode::Space;
            case GLFW_KEY_APOSTROPHE:
                return KeyCode::Apostrophe;
            case GLFW_KEY_COMMA:
                return KeyCode::Comma;
            case GLFW_KEY_MINUS:
                return KeyCode::Minus;
            case GLFW_KEY_PERIOD:
                return KeyCode::Period;
            case GLFW_KEY_SLASH:
                return KeyCode::Slash;
            case GLFW_KEY_0:
                return KeyCode::Number0;
            case GLFW_KEY_1:
                return KeyCode::Number1;
            case GLFW_KEY_2:
                return KeyCode::Number2;
            case GLFW_KEY_3:
                return KeyCode::Number3;
            case GLFW_KEY_4:
                return KeyCode::Number4;
            case GLFW_KEY_5:
                return KeyCode::Number5;
            case GLFW_KEY_6:
                return KeyCode::Number6;
            case GLFW_KEY_7:
                return KeyCode::Number7;
            case GLFW_KEY_8:
                return KeyCode::Number8;
            case GLFW_KEY_9:
                return KeyCode::Number9;
            case GLFW_KEY_SEMICOLON:
                return KeyCode::Semicolon;
            case GLFW_KEY_EQUAL:
                return KeyCode::Equal;
            case GLFW_KEY_A:
                return KeyCode::A;
            case GLFW_KEY_B:
                return KeyCode::B;
            case GLFW_KEY_C:
                return KeyCode::C;
            case GLFW_KEY_D:
                return KeyCode::D;
            case GLFW_KEY_E:
                return KeyCode::E;
            case GLFW_KEY_F:
                return KeyCode::F;
            case GLFW_KEY_G:
                return KeyCode::G;
            case GLFW_KEY_H:
                return KeyCode::H;
            case GLFW_KEY_I:
                return KeyCode::I;
            case GLFW_KEY_J:
                return KeyCode::J;
            case GLFW_KEY_K:
                return KeyCode::K;
            case GLFW_KEY_L:
                return KeyCode::L;
            case GLFW_KEY_M:
                return KeyCode::M;
            case GLFW_KEY_N:
                return KeyCode::N;
            case GLFW_KEY_O:
                return KeyCode::O;
            case GLFW_KEY_P:
                return KeyCode::P;
            case GLFW_KEY_Q:
                return KeyCode::Q;
            case GLFW_KEY_R:
                return KeyCode::R;
            case GLFW_KEY_S:
                return KeyCode::S;
            case GLFW_KEY_T:
                return KeyCode::T;
            case GLFW_KEY_U:
                return KeyCode::U;
            case GLFW_KEY_V:
                return KeyCode::V;
            case GLFW_KEY_W:
                return KeyCode::W;
            case GLFW_KEY_X:
                return KeyCode::X;
            case GLFW_KEY_Y:
                return KeyCode::Y;
            case GLFW_KEY_Z:
                return KeyCode::Z;
            case GLFW_KEY_LEFT_BRACKET:
                return KeyCode::LeftBracket;
            case GLFW_KEY_BACKSLASH:
                return KeyCode::Backslash;
            case GLFW_KEY_RIGHT_BRACKET:
                return KeyCode::RightBracket;
            case GLFW_KEY_GRAVE_ACCENT:
                return KeyCode::GraveAccent;
            case GLFW_KEY_ESCAPE:
                return KeyCode::Escape;
            case GLFW_KEY_ENTER:
                return KeyCode::Enter;
            case GLFW_KEY_TAB:
                return KeyCode::Tab;
            case GLFW_KEY_BACKSPACE:
                return KeyCode::Backspace;
            case GLFW_KEY_INSERT:
                return KeyCode::Insert;
            case GLFW_KEY_DELETE:
                return KeyCode::Delete;
            case GLFW_KEY_RIGHT:
                return KeyCode::Right;
            case GLFW_KEY_LEFT:
                return KeyCode::Left;
            case GLFW_KEY_DOWN:
                return KeyCode::Down;
            case GLFW_KEY_UP:
                return KeyCode::Up;
            case GLFW_KEY_PAGE_UP:
                return KeyCode::PageUp;
            case GLFW_KEY_PAGE_DOWN:
                return KeyCode::PageDown;
            case GLFW_KEY_HOME:
                return KeyCode::Home;
            case GLFW_KEY_END:
                return KeyCode::End;
            case GLFW_KEY_CAPS_LOCK:
                return KeyCode::CapsLock;
            case GLFW_KEY_SCROLL_LOCK:
                return KeyCode::ScrollLock;
            case GLFW_KEY_NUM_LOCK:
                return KeyCode::NumLock;
            case GLFW_KEY_PRINT_SCREEN:
                return KeyCode::PrintScreen;
            case GLFW_KEY_PAUSE:
                return KeyCode::Pause;
            case GLFW_KEY_F1:
                return KeyCode::F1;
            case GLFW_KEY_F2:
                return KeyCode::F2;
            case GLFW_KEY_F3:
                return KeyCode::F3;
            case GLFW_KEY_F4:
                return KeyCode::F4;
            case GLFW_KEY_F5:
                return KeyCode::F5;
            case GLFW_KEY_F6:
                return KeyCode::F6;
            case GLFW_KEY_F7:
                return KeyCode::F7;
            case GLFW_KEY_F8:
                return KeyCode::F8;
            case GLFW_KEY_F9:
                return KeyCode::F9;
            case GLFW_KEY_F10:
                return KeyCode::F10;
            case GLFW_KEY_F11:
                return KeyCode::F11;
            case GLFW_KEY_F12:
                return KeyCode::F12;
            case GLFW_KEY_LEFT_SHIFT:
                return KeyCode::LeftShift;
            case GLFW_KEY_LEFT_CONTROL:
                return KeyCode::LeftControl;
            case GLFW_KEY_LEFT_ALT:
                return KeyCode::LeftAlt;
            case GLFW_KEY_LEFT_SUPER:
                return KeyCode::LeftSuper;
            case GLFW_KEY_RIGHT_SHIFT:
                return KeyCode::RightShift;
            case GLFW_KEY_RIGHT_CONTROL:
                return KeyCode::RightControl;
            case GLFW_KEY_RIGHT_ALT:
                return KeyCode::RightAlt;
            case GLFW_KEY_RIGHT_SUPER:
                return KeyCode::RightSuper;
            case GLFW_KEY_MENU:
                return KeyCode::Menu;
            default:
                return KeyCode::Unknown;
            }
        }

        MouseButton ToMouseButton(int button) {
            switch (button) {
            case GLFW_MOUSE_BUTTON_LEFT:
                return MouseButton::Left;
            case GLFW_MOUSE_BUTTON_RIGHT:
                return MouseButton::Right;
            case GLFW_MOUSE_BUTTON_MIDDLE:
                return MouseButton::Middle;
            case GLFW_MOUSE_BUTTON_4:
                return MouseButton::Button4;
            case GLFW_MOUSE_BUTTON_5:
                return MouseButton::Button5;
            case GLFW_MOUSE_BUTTON_6:
                return MouseButton::Button6;
            case GLFW_MOUSE_BUTTON_7:
                return MouseButton::Button7;
            case GLFW_MOUSE_BUTTON_8:
                return MouseButton::Button8;
            default:
                return MouseButton::Count;
            }
        }

        InputButtonAction ToButtonAction(int action) {
            switch (action) {
            case GLFW_PRESS:
                return InputButtonAction::Press;
            case GLFW_REPEAT:
                return InputButtonAction::Repeat;
            default:
                return InputButtonAction::Release;
            }
        }

        InputModifierMask ToModifierMask(int modifiers) {
            InputModifierMask result = 0;
            if ((modifiers & GLFW_MOD_SHIFT) != 0) {
                result |= ToMask(InputModifier::Shift);
            }
            if ((modifiers & GLFW_MOD_CONTROL) != 0) {
                result |= ToMask(InputModifier::Control);
            }
            if ((modifiers & GLFW_MOD_ALT) != 0) {
                result |= ToMask(InputModifier::Alt);
            }
            if ((modifiers & GLFW_MOD_SUPER) != 0) {
                result |= ToMask(InputModifier::Super);
            }
            if ((modifiers & GLFW_MOD_CAPS_LOCK) != 0) {
                result |= ToMask(InputModifier::CapsLock);
            }
            if ((modifiers & GLFW_MOD_NUM_LOCK) != 0) {
                result |= ToMask(InputModifier::NumLock);
            }
            return result;
        }
    }  // namespace

    /**
     * @brief Implementation class that hides GLFW details.
     */
    class GLFWWindow::Impl {
    public:
        /**
         * @brief Constructs the implementation with window configuration.
         * 
         * @param config Window configuration parameters.
         */
        explicit Impl(const WindowConfig& config) : config_(config) {
        }

        /**
         * @brief Destroys the implementation and cleans up GLFW resources.
         */
        ~Impl() {
#if defined(_WIN32)
            if (tray_icon_visible_) {
                SetTrayIcon({});
            }
            if (desktop_integration_ == DesktopIntegrationMode::DesktopBackground) {
                SetDesktopIntegration(DesktopIntegrationMode::Normal);
            }
            if (window_) {
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    SetWindowLongPtrW(
                        hwnd, GWL_EXSTYLE,
                        GetWindowLongPtrW(hwnd, GWL_EXSTYLE) &
                            ~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP));
                    if (original_window_proc_) {
                        SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                            reinterpret_cast<LONG_PTR>(original_window_proc_));
                    }
                    RemovePropW(hwnd, L"LeisureWindowImpl");
                }
            }
#endif
            if (window_) {
                glfwDestroyWindow(window_);
                LOG_INFO("Window destroyed");
            }
        }

        /**
         * @brief Initializes GLFW and creates the window.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize() {
            if (!glfwInit()) {
                LOG_ERROR("Failed to initialize GLFW");
                return false;
            }

            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
            glfwWindowHint(GLFW_DECORATED,
                           config_.decorated ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER,
                           config_.transparent ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_FLOATING,
                           config_.always_on_top ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_MOUSE_PASSTHROUGH,
                           config_.mouse_passthrough ? GLFW_TRUE : GLFW_FALSE);
            
            if (!config_.resizable) {
                glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
            }

            window_ = glfwCreateWindow(config_.width, config_.height,
                                       config_.title.c_str(), nullptr, nullptr);

            if (!window_) {
                LOG_ERROR("Failed to create GLFW window");
                glfwTerminate();
                return false;
            }

#if defined(_WIN32)
            // GLFW's default Win32 class brush exposes a bright client area
            // before the first swapchain present. Paint a stable dark startup
            // surface immediately so shader/resource initialization never
            // appears as a frozen white window.
            if (HWND native_window = glfwGetWin32Window(window_)) {
                SetClassLongPtrW(
                    native_window, GCLP_HBRBACKGROUND,
                    reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
                RECT client_rect{};
                HDC device_context = GetDC(native_window);
                if (device_context && GetClientRect(native_window,
                                                     &client_rect)) {
                    FillRect(device_context, &client_rect,
                             static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                }
                if (device_context) {
                    ReleaseDC(native_window, device_context);
                }
            }
#endif

            glfwSetWindowUserPointer(window_, this);
            glfwGetWindowSize(window_, &content_width_, &content_height_);
            glfwGetFramebufferSize(window_, &framebuffer_width_,
                                   &framebuffer_height_);
            glfwSetFramebufferSizeCallback(window_, FramebufferSizeCallback);
            glfwSetWindowSizeCallback(window_, WindowSizeCallback);
            glfwSetWindowCloseCallback(window_, WindowCloseCallback);
            glfwSetKeyCallback(window_, KeyCallback);
            glfwSetCharCallback(window_, CharCallback);
            glfwSetMouseButtonCallback(window_, MouseButtonCallback);
            glfwSetCursorPosCallback(window_, CursorPositionCallback);
            glfwSetScrollCallback(window_, ScrollCallback);

            LOG_INFO("Window created: {}x{} - {}", config_.width, config_.height,
                     config_.title);

            if (config_.mode == WindowMode::BorderlessFullscreen &&
                !SetWindowMode(config_.mode)) {
                return false;
            }
#if defined(_WIN32)
            if (config_.desktop_integration != DesktopIntegrationMode::Normal &&
                !SetDesktopIntegration(config_.desktop_integration)) {
                return false;
            }
            if (config_.tray_icon.visible && !SetTrayIcon(config_.tray_icon)) {
                return false;
            }
#endif
            
            return true;
        }

        /**
         * @brief Processes window events.
         * 
         * @return true if window should remain open.
         */
        bool Update() {
            glfwPollEvents();
            return !ShouldClose();
        }

        /**
         * @brief Swaps front and back buffers.
         */
        void SwapBuffers() {
            if (window_) {
                glfwSwapBuffers(window_);
            }
        }

        /**
         * @brief Checks if window close was requested.
         * 
         * @return true if close requested.
         */
        bool ShouldClose() const {
            return window_ && glfwWindowShouldClose(window_);
        }

        void RequestClose() {
            if (window_) {
                glfwSetWindowShouldClose(window_, GLFW_TRUE);
            }
        }

        /**
         * @brief Gets window width.
         * 
         * @return int current width.
         */
        int GetWidth() const {
            return framebuffer_width_;
        }

        /**
         * @brief Gets window height.
         * 
         * @return int current height.
         */
        int GetHeight() const {
            return framebuffer_height_;
        }

        int GetFramebufferWidth() const {
            return framebuffer_width_;
        }

        int GetFramebufferHeight() const {
            return framebuffer_height_;
        }

        int GetContentWidth() const {
            return content_width_;
        }

        int GetContentHeight() const {
            return content_height_;
        }

        bool SetWindowMode(WindowMode mode) {
            if (!window_ || mode == mode_) {
                return window_ != nullptr;
            }
            if (mode == WindowMode::BorderlessFullscreen) {
                glfwGetWindowPos(window_, &windowed_x_, &windowed_y_);
                glfwGetWindowSize(window_, &windowed_width_, &windowed_height_);
                GLFWmonitor* monitor = glfwGetWindowMonitor(window_);
                if (!monitor) {
                    monitor = glfwGetPrimaryMonitor();
                }
                const GLFWvidmode* video_mode =
                    monitor ? glfwGetVideoMode(monitor) : nullptr;
                if (!monitor || !video_mode) {
                    LOG_ERROR("Unable to resolve a monitor for fullscreen mode");
                    return false;
                }
                glfwSetWindowMonitor(window_, monitor, 0, 0, video_mode->width,
                                     video_mode->height,
                                     video_mode->refreshRate);
            } else {
                glfwSetWindowMonitor(window_, nullptr, windowed_x_, windowed_y_,
                                     std::max(windowed_width_, 1),
                                     std::max(windowed_height_, 1),
                                     GLFW_DONT_CARE);
            }
            mode_ = mode;
            return true;
        }

        WindowMode GetWindowMode() const { return mode_; }

        bool SetDecorated(bool decorated) {
            if (!window_) return false;
            glfwSetWindowAttrib(window_, GLFW_DECORATED,
                                decorated ? GLFW_TRUE : GLFW_FALSE);
            return true;
        }
        bool IsDecorated() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_DECORATED);
        }
        bool SetAlwaysOnTop(bool always_on_top) {
            if (!window_) return false;
            glfwSetWindowAttrib(window_, GLFW_FLOATING,
                                always_on_top ? GLFW_TRUE : GLFW_FALSE);
            return true;
        }
        bool IsAlwaysOnTop() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_FLOATING);
        }
        bool SetMousePassthrough(bool passthrough) {
            if (!window_) return false;
            glfwSetWindowAttrib(window_, GLFW_MOUSE_PASSTHROUGH,
                                passthrough ? GLFW_TRUE : GLFW_FALSE);
            return glfwGetWindowAttrib(window_, GLFW_MOUSE_PASSTHROUGH) ==
                   (passthrough ? GLFW_TRUE : GLFW_FALSE);
        }
        bool IsMousePassthrough() const {
            return window_ &&
                   glfwGetWindowAttrib(window_, GLFW_MOUSE_PASSTHROUGH);
        }

        bool SetVisible(bool visible) {
            if (!window_) return false;
            if (visible) {
                glfwShowWindow(window_);
            } else {
                glfwHideWindow(window_);
            }
            return IsVisible() == visible;
        }

        bool IsVisible() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_VISIBLE);
        }

        bool SetCursorCaptured(bool captured) {
            if (!window_) {
                return false;
            }
            glfwSetInputMode(window_, GLFW_CURSOR,
                             captured ? GLFW_CURSOR_DISABLED
                                      : GLFW_CURSOR_NORMAL);
            if (glfwRawMouseMotionSupported()) {
                glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION,
                                 captured ? GLFW_TRUE : GLFW_FALSE);
            }
            return IsCursorCaptured() == captured;
        }

        bool IsCursorCaptured() const {
            return window_ &&
                   glfwGetInputMode(window_, GLFW_CURSOR) ==
                       GLFW_CURSOR_DISABLED;
        }
        bool SetTransparent(bool transparent) {
            if (!window_ ||
                (transparent && glfwGetWindowAttrib(
                    window_, GLFW_TRANSPARENT_FRAMEBUFFER) != GLFW_TRUE)) {
                return false;
            }
            transparent_enabled_ = transparent;
            return true;
        }
        bool IsTransparent() const {
            return window_ && transparent_enabled_;
        }

        bool SetDesktopIntegration(DesktopIntegrationMode mode) {
#if defined(_WIN32)
            if (!window_) return false;
            if (mode == desktop_integration_) return true;
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            if (mode == DesktopIntegrationMode::DesktopBackground) {
                HWND progman = FindWindowW(L"Progman", nullptr);
                if (!progman) return false;
                DWORD_PTR ignored = 0;
                SendMessageTimeoutW(progman, 0x052Cu, 0, 0,
                                    SMTO_NORMAL, 1000, &ignored);
                struct Search { HWND worker = nullptr; } search;
                EnumWindows([](HWND top, LPARAM data) -> BOOL {
                    HWND def_view = FindWindowExW(top, nullptr,
                                                  L"SHELLDLL_DefView", nullptr);
                    if (!def_view) return TRUE;
                    auto* result = reinterpret_cast<Search*>(data);
                    result->worker = FindWindowExW(nullptr, top,
                                                   L"WorkerW", nullptr);
                    return FALSE;
                }, reinterpret_cast<LPARAM>(&search));
                HWND host = search.worker ? search.worker : progman;
                RECT bounds{};
                if (!GetClientRect(host, &bounds)) return false;
                desktop_previous_parent_ = GetParent(hwnd);
                desktop_previous_style_ = GetWindowLongPtrW(hwnd, GWL_STYLE);
                desktop_previous_ex_style_ =
                    GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                glfwGetWindowPos(window_, &windowed_x_, &windowed_y_);
                glfwGetWindowSize(window_, &windowed_width_, &windowed_height_);
                SetLastError(ERROR_SUCCESS);
                const HWND previous = SetParent(hwnd, host);
                if (!previous && GetLastError() != ERROR_SUCCESS) return false;
                SetWindowLongPtrW(
                    hwnd, GWL_STYLE,
                    (desktop_previous_style_ &
                     ~(WS_OVERLAPPEDWINDOW | WS_POPUP)) |
                        WS_CHILD | WS_VISIBLE);
                SetWindowPos(hwnd, HWND_BOTTOM, 0, 0,
                             bounds.right - bounds.left,
                             bounds.bottom - bounds.top,
                             SWP_FRAMECHANGED | SWP_SHOWWINDOW);
                LOG_INFO("Window attached to desktop {} host",
                         search.worker ? "WorkerW" : "Progman fallback");
            } else {
                SetLastError(ERROR_SUCCESS);
                const HWND previous = SetParent(hwnd, desktop_previous_parent_);
                if (!previous && GetLastError() != ERROR_SUCCESS) return false;
                SetWindowLongPtrW(
                    hwnd, GWL_STYLE,
                    desktop_previous_style_ != 0
                        ? desktop_previous_style_
                        : (config_.decorated ? WS_OVERLAPPEDWINDOW : WS_POPUP));
                if (desktop_previous_ex_style_ != 0) {
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                                      desktop_previous_ex_style_);
                }
                SetWindowPos(hwnd, nullptr, windowed_x_, windowed_y_,
                             std::max(windowed_width_, 1),
                             std::max(windowed_height_, 1),
                             SWP_FRAMECHANGED | SWP_NOZORDER | SWP_SHOWWINDOW);
                desktop_previous_parent_ = nullptr;
                desktop_previous_style_ = 0;
                desktop_previous_ex_style_ = 0;
                LOG_INFO("Window detached from desktop WorkerW host");
            }
            desktop_integration_ = mode;
            return true;
#else
            (void)mode;
            return false;
#endif
        }

        DesktopIntegrationMode GetDesktopIntegration() const {
            return desktop_integration_;
        }

        bool SetTrayIcon(const TrayIconConfig& config) {
#if defined(_WIN32)
            if (!window_) return false;
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            config_.tray_icon = config;
            if (!config.visible && !tray_icon_visible_ &&
                !original_window_proc_) {
                return true;
            }
            if (!original_window_proc_) {
                SetPropW(hwnd, L"LeisureWindowImpl", this);
                original_window_proc_ = reinterpret_cast<WNDPROC>(
                    SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                        reinterpret_cast<LONG_PTR>(&ShellWindowProc)));
                taskbar_created_message_ = RegisterWindowMessageW(
                    L"TaskbarCreated");
            }
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.hWnd = hwnd;
            data.uID = 1;
            if (!config.visible) {
                const bool result = !tray_icon_visible_ ||
                    Shell_NotifyIconW(NIM_DELETE, &data) != FALSE;
                tray_icon_visible_ = false;
                return result;
            }
            data.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
            data.uCallbackMessage = kTrayCallbackMessage;
            data.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
            std::wstring tooltip;
            if (!config.tooltip.empty()) {
                const int count = MultiByteToWideChar(CP_UTF8, 0,
                    config.tooltip.c_str(), -1, nullptr, 0);
                if (count > 1) {
                    tooltip.resize(static_cast<size_t>(count));
                    MultiByteToWideChar(CP_UTF8, 0, config.tooltip.c_str(), -1,
                                        tooltip.data(), count);
                    tooltip.resize(static_cast<size_t>(count - 1));
                }
            }
            wcsncpy_s(data.szTip, tooltip.empty() ? L"Leisure Engine" :
                      tooltip.c_str(), _TRUNCATE);
            const DWORD action = tray_icon_visible_ ? NIM_MODIFY : NIM_ADD;
            if (!Shell_NotifyIconW(action, &data)) return false;
            tray_icon_visible_ = true;
            return true;
#else
            (void)config;
            return false;
#endif
        }

#if defined(_WIN32)
        static constexpr UINT kTrayCallbackMessage = WM_APP + 0x36u;
        static LRESULT CALLBACK ShellWindowProc(HWND hwnd, UINT message,
                                                WPARAM wparam,
                                                LPARAM lparam) {
            auto* self = reinterpret_cast<Impl*>(
                GetPropW(hwnd, L"LeisureWindowImpl"));
            if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
            if (self->taskbar_created_message_ != 0 &&
                message == self->taskbar_created_message_) {
                const bool restore_desktop = self->desktop_integration_ ==
                    DesktopIntegrationMode::DesktopBackground;
                self->tray_icon_visible_ = false;
                if (self->config_.tray_icon.visible)
                    self->SetTrayIcon(self->config_.tray_icon);
                if (restore_desktop) {
                    const HWND restore_parent = self->desktop_previous_parent_;
                    const LONG_PTR restore_style =
                        self->desktop_previous_style_;
                    const LONG_PTR restore_ex_style =
                        self->desktop_previous_ex_style_;
                    const int restore_x = self->windowed_x_;
                    const int restore_y = self->windowed_y_;
                    const int restore_width = self->windowed_width_;
                    const int restore_height = self->windowed_height_;
                    self->desktop_integration_ = DesktopIntegrationMode::Normal;
                    if (self->SetDesktopIntegration(
                            DesktopIntegrationMode::DesktopBackground)) {
                        // Reattachment captures the temporary child state.
                        // Keep the original pre-desktop state so a later user
                        // toggle still restores the actual normal window.
                        self->desktop_previous_parent_ = restore_parent;
                        self->desktop_previous_style_ = restore_style;
                        self->desktop_previous_ex_style_ = restore_ex_style;
                        self->windowed_x_ = restore_x;
                        self->windowed_y_ = restore_y;
                        self->windowed_width_ = restore_width;
                        self->windowed_height_ = restore_height;
                    }
                }
                return 0;
            }
            if (message == kTrayCallbackMessage &&
                (static_cast<UINT>(lparam) == WM_LBUTTONUP ||
                 static_cast<UINT>(lparam) == WM_LBUTTONDBLCLK)) {
                self->SetVisible(true);
                SetForegroundWindow(hwnd);
                return 0;
            }
            if (message == kTrayCallbackMessage &&
                static_cast<UINT>(lparam) == WM_RBUTTONUP) {
                HMENU menu = CreatePopupMenu();
                if (menu) {
                    AppendMenuW(menu, MF_STRING, 1,
                                IsWindowVisible(hwnd) ? L"Hide" : L"Show");
                    AppendMenuW(menu, MF_STRING, 2,
                        self->desktop_integration_ ==
                                DesktopIntegrationMode::DesktopBackground
                            ? L"Leave desktop background"
                            : L"Use as desktop background");
                    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(menu, MF_STRING, 3, L"Exit");
                    POINT point{};
                    GetCursorPos(&point);
                    SetForegroundWindow(hwnd);
                    const UINT command = TrackPopupMenu(
                        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                        point.x, point.y, 0, hwnd, nullptr);
                    DestroyMenu(menu);
                    if (command == 1) {
                        self->SetVisible(!self->IsVisible());
                    } else if (command == 2) {
                        self->SetDesktopIntegration(
                            self->desktop_integration_ ==
                                    DesktopIntegrationMode::DesktopBackground
                                ? DesktopIntegrationMode::Normal
                                : DesktopIntegrationMode::DesktopBackground);
                    } else if (command == 3 && self->window_) {
                        glfwSetWindowShouldClose(self->window_, GLFW_TRUE);
                    }
                }
                return 0;
            }
            return CallWindowProcW(self->original_window_proc_, hwnd, message,
                                   wparam, lparam);
        }
#endif

        /**
         * @brief Sets resize callback.
         * 
         * @param callback Resize event handler.
         */
        void SetResizeCallback(std::function<void(int, int)> callback) {
            resize_callback_ = std::move(callback);
        }

        /**
         * @brief Sets close callback.
         * 
         * @param callback Close event handler.
         */
        void SetCloseCallback(std::function<bool()> callback) {
            close_callback_ = std::move(callback);
        }

        void SetKeyCallback(std::function<void(const KeyEvent&)> callback) {
            key_callback_ = std::move(callback);
        }

        void SetMouseButtonCallback(
            std::function<void(const MouseButtonEvent&)> callback) {
            mouse_button_callback_ = std::move(callback);
        }

        void
        SetMouseMoveCallback(std::function<void(const MouseMoveEvent&)> callback) {
            mouse_move_callback_ = std::move(callback);
            if (window_ && mouse_move_callback_) {
                double x = 0.0;
                double y = 0.0;
                glfwGetCursorPos(window_, &x, &y);
                mouse_move_callback_(MouseMoveEvent{
                    .position = Vec2(static_cast<float>(x), static_cast<float>(y)),
                });
            }
        }

        void SetMouseScrollCallback(
            std::function<void(const MouseScrollEvent&)> callback) {
            mouse_scroll_callback_ = std::move(callback);
        }

        void SetTextInputCallback(
            std::function<void(const TextInputEvent&)> callback) {
            text_input_callback_ = std::move(callback);
        }

        /**
         * @brief Gets the native GLFW window handle (for internal use only).
         * 
         * @return GLFWwindow* pointer.
         */
        GLFWwindow* GetNativeWindow() const {
            return window_;
        }

    private:
        /**
         * @brief Static callback for framebuffer size changes.
         * 
         * @param window GLFW window pointer.
         * @param width New framebuffer width.
         * @param height New framebuffer height.
         */
        static void FramebufferSizeCallback(GLFWwindow* window, int width,
                                            int height) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self) {
                self->framebuffer_width_ = width;
                self->framebuffer_height_ = height;
                
                if (self->resize_callback_) {
                    self->resize_callback_(width, height);
                }
            }
        }

        static void WindowSizeCallback(GLFWwindow* window, int width, int height) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self) {
                self->content_width_ = width;
                self->content_height_ = height;
            }
        }

        static void WindowCloseCallback(GLFWwindow* window) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (!self) {
                return;
            }

#if defined(_WIN32)
            // With a tray icon, the title-bar close button means "hide".
            // The tray menu's Exit command sets the close flag directly and
            // therefore remains the only shell action that terminates.
            if (self->tray_icon_visible_) {
                glfwSetWindowShouldClose(window, GLFW_FALSE);
                self->SetVisible(false);
                return;
            }
#endif

            if (self->close_callback_ && !self->close_callback_()) {
                glfwSetWindowShouldClose(window, GLFW_FALSE);
            }
        }

        static void KeyCallback(GLFWwindow* window, int key, int scancode,
                                int action, int modifiers) {
            (void)scancode;
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self && self->key_callback_) {
                self->key_callback_(KeyEvent{
                    .key = ToKeyCode(key),
                    .action = ToButtonAction(action),
                    .modifiers = ToModifierMask(modifiers),
                });
            }
        }

        static void CharCallback(GLFWwindow* window, unsigned int codepoint) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (!self || !self->text_input_callback_) {
                return;
            }
            std::string utf8 = CodepointToUtf8(codepoint);
            if (!utf8.empty()) {
                self->text_input_callback_(TextInputEvent{
                    .utf8 = std::move(utf8),
                });
            }
        }

        static void MouseButtonCallback(GLFWwindow* window, int button, int action,
                                        int modifiers) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self && self->mouse_button_callback_) {
                self->mouse_button_callback_(MouseButtonEvent{
                    .button = ToMouseButton(button),
                    .action = ToButtonAction(action),
                    .modifiers = ToModifierMask(modifiers),
                });
            }
        }

        static void CursorPositionCallback(GLFWwindow* window, double x, double y) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self && self->mouse_move_callback_) {
                self->mouse_move_callback_(MouseMoveEvent{
                    .position = Vec2(static_cast<float>(x), static_cast<float>(y)),
                });
            }
        }

        static void ScrollCallback(GLFWwindow* window, double x_offset,
                                   double y_offset) {
            auto* self = static_cast<Impl*>(glfwGetWindowUserPointer(window));
            if (self && self->mouse_scroll_callback_) {
                self->mouse_scroll_callback_(MouseScrollEvent{
                    .offset = Vec2(static_cast<float>(x_offset),
                        static_cast<float>(y_offset)),
                });
            }
        }

        WindowConfig config_;
        GLFWwindow* window_ = nullptr;
        int content_width_ = 0;
        int content_height_ = 0;
        int framebuffer_width_ = 0;
        int framebuffer_height_ = 0;
        WindowMode mode_ = WindowMode::Windowed;
        int windowed_x_ = 100;
        int windowed_y_ = 100;
        int windowed_width_ = 1280;
        int windowed_height_ = 720;
        std::function<void(int, int)> resize_callback_;
        std::function<bool()> close_callback_;
        std::function<void(const KeyEvent&)> key_callback_;
        std::function<void(const MouseButtonEvent&)> mouse_button_callback_;
        std::function<void(const MouseMoveEvent&)> mouse_move_callback_;
        std::function<void(const MouseScrollEvent&)> mouse_scroll_callback_;
        std::function<void(const TextInputEvent&)> text_input_callback_;
        DesktopIntegrationMode desktop_integration_ =
            DesktopIntegrationMode::Normal;
        bool transparent_enabled_ = config_.transparent;
#if defined(_WIN32)
        HWND desktop_previous_parent_ = nullptr;
        LONG_PTR desktop_previous_style_ = 0;
        LONG_PTR desktop_previous_ex_style_ = 0;
        bool tray_icon_visible_ = false;
        WNDPROC original_window_proc_ = nullptr;
        UINT taskbar_created_message_ = 0;
#endif
    };

    GLFWWindow::GLFWWindow(const WindowConfig& config)
        : impl_(std::make_unique<Impl>(config)) {
    }

    GLFWWindow::~GLFWWindow() = default;

    bool GLFWWindow::Initialize() {
        return impl_->Initialize();
    }

    bool GLFWWindow::Update() {
        return impl_->Update();
    }

    void GLFWWindow::SwapBuffers() {
        impl_->SwapBuffers();
    }

    bool GLFWWindow::ShouldClose() const {
        return impl_->ShouldClose();
    }

    void GLFWWindow::RequestClose() {
        impl_->RequestClose();
    }

    int GLFWWindow::GetWidth() const {
        return impl_->GetWidth();
    }

    int GLFWWindow::GetHeight() const {
        return impl_->GetHeight();
    }

    int GLFWWindow::GetFramebufferWidth() const {
        return impl_->GetFramebufferWidth();
    }

    int GLFWWindow::GetFramebufferHeight() const {
        return impl_->GetFramebufferHeight();
    }

    int GLFWWindow::GetContentWidth() const {
        return impl_->GetContentWidth();
    }

    int GLFWWindow::GetContentHeight() const {
        return impl_->GetContentHeight();
    }

    bool GLFWWindow::SetWindowMode(WindowMode mode) {
        return impl_->SetWindowMode(mode);
    }

    WindowMode GLFWWindow::GetWindowMode() const {
        return impl_->GetWindowMode();
    }

    bool GLFWWindow::SetDecorated(bool decorated) {
        return impl_->SetDecorated(decorated);
    }
    bool GLFWWindow::IsDecorated() const { return impl_->IsDecorated(); }
    bool GLFWWindow::SetAlwaysOnTop(bool value) {
        return impl_->SetAlwaysOnTop(value);
    }
    bool GLFWWindow::IsAlwaysOnTop() const { return impl_->IsAlwaysOnTop(); }
    bool GLFWWindow::SetMousePassthrough(bool value) {
        return impl_->SetMousePassthrough(value);
    }
    bool GLFWWindow::IsMousePassthrough() const {
        return impl_->IsMousePassthrough();
    }
    bool GLFWWindow::SetVisible(bool visible) {
        return impl_->SetVisible(visible);
    }
    bool GLFWWindow::IsVisible() const { return impl_->IsVisible(); }

    bool GLFWWindow::SetCursorCaptured(bool captured) {
        return impl_->SetCursorCaptured(captured);
    }

    bool GLFWWindow::IsCursorCaptured() const {
        return impl_->IsCursorCaptured();
    }
    bool GLFWWindow::SetTransparent(bool transparent) {
        return impl_->SetTransparent(transparent);
    }
    bool GLFWWindow::IsTransparent() const { return impl_->IsTransparent(); }
    bool GLFWWindow::SetDesktopIntegration(DesktopIntegrationMode mode) {
        return impl_->SetDesktopIntegration(mode);
    }
    DesktopIntegrationMode GLFWWindow::GetDesktopIntegration() const {
        return impl_->GetDesktopIntegration();
    }
    bool GLFWWindow::SetTrayIcon(const TrayIconConfig& config) {
        return impl_->SetTrayIcon(config);
    }

    void GLFWWindow::SetResizeCallback(std::function<void(int, int)> callback) {
        impl_->SetResizeCallback(std::move(callback));
    }

    void GLFWWindow::SetCloseCallback(std::function<bool()> callback) {
        impl_->SetCloseCallback(std::move(callback));
    }

    void GLFWWindow::SetKeyCallback(std::function<void(const KeyEvent&)> callback) {
        impl_->SetKeyCallback(std::move(callback));
    }

    void GLFWWindow::SetMouseButtonCallback(
        std::function<void(const MouseButtonEvent&)> callback) {
        impl_->SetMouseButtonCallback(std::move(callback));
    }

    void GLFWWindow::SetMouseMoveCallback(
        std::function<void(const MouseMoveEvent&)> callback) {
        impl_->SetMouseMoveCallback(std::move(callback));
    }

    void GLFWWindow::SetMouseScrollCallback(
        std::function<void(const MouseScrollEvent&)> callback) {
        impl_->SetMouseScrollCallback(std::move(callback));
    }

    void GLFWWindow::SetTextInputCallback(
        std::function<void(const TextInputEvent&)> callback) {
        impl_->SetTextInputCallback(std::move(callback));
    }

    WindowNativeHandle GLFWWindow::GetNativeHandle() const {
        return WindowNativeHandle{
            .type = WindowNativeHandleType::GLFW,
            .handle = impl_->GetNativeWindow(),
        };
    }

    void* GLFWWindow::GetNativeWindow() const {
        return GetNativeHandle().handle;
    }
} // namespace leisure
