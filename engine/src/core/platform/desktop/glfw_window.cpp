#include "glfw_window.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <unordered_set>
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
#include <imm.h>
#include <shellapi.h>
#endif
#include <leisure/core/logger.h>

namespace leisure {
    namespace {
#if defined(_WIN32)
        std::wstring Utf8ToWide(std::string_view text) {
            if (text.empty()) return {};
            const int count = MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                static_cast<int>(text.size()), nullptr, 0);
            if (count <= 0) return {};
            std::wstring result(static_cast<std::size_t>(count), L'\0');
            if (MultiByteToWideChar(
                    CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                    static_cast<int>(text.size()), result.data(), count) !=
                count) {
                return {};
            }
            return result;
        }

        std::string WideToUtf8(std::wstring_view text) {
            if (text.empty()) return {};
            const int count = WideCharToMultiByte(
                CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            if (count <= 0) return {};
            std::string result(static_cast<std::size_t>(count), '\0');
            if (WideCharToMultiByte(
                    CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                    static_cast<int>(text.size()), result.data(), count,
                    nullptr, nullptr) != count) {
                return {};
            }
            return result;
        }
#endif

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
                    if (default_ime_context_) {
                        ImmAssociateContext(hwnd, default_ime_context_);
                    }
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
                           (config_.transparent ||
                            config_.transparent_framebuffer)
                               ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_FLOATING,
                           config_.always_on_top ? GLFW_TRUE : GLFW_FALSE);
            glfwWindowHint(GLFW_MOUSE_PASSTHROUGH,
                           config_.mouse_passthrough ? GLFW_TRUE : GLFW_FALSE);
            if (!config_.visible ||
                config_.activation_policy ==
                    WindowActivationPolicy::NeverActivate) {
                // Keep the native window hidden until WS_EX_NOACTIVATE has
                // been applied, or until the application finishes startup.
                glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            }
            if (config_.activation_policy ==
                WindowActivationPolicy::NeverActivate) {
                glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
                glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
            }
            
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
#if defined(_WIN32)
            if (!EnsureWindowSubclass()) {
                LOG_ERROR("Failed to install the Windows lifecycle/input hook");
                return false;
            }
            if (HWND native_window = glfwGetWin32Window(window_)) {
                default_ime_context_ = ImmGetContext(native_window);
                if (default_ime_context_) {
                    ImmReleaseContext(native_window, default_ime_context_);
                }
            }
#endif

            if (!SetActivationPolicy(config_.activation_policy)) {
                LOG_ERROR("Requested window activation policy is unavailable");
                return false;
            }
            if (config_.activation_policy ==
                    WindowActivationPolicy::NeverActivate &&
                config_.visible &&
                !SetVisible(true)) {
                LOG_ERROR("Failed to show passive window without activation");
                return false;
            }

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

        bool SetTitle(std::string_view title) {
            if (!window_) return false;
            config_.title = std::string(title);
            glfwSetWindowTitle(window_, config_.title.c_str());
            return true;
        }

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
#if defined(_WIN32)
            if (activation_policy_ == WindowActivationPolicy::NeverActivate) {
                HWND hwnd = glfwGetWin32Window(window_);
                if (!hwnd) return false;
                if (!SetWindowPos(
                        hwnd, always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST,
                        0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)) {
                    return false;
                }
                return IsAlwaysOnTop() == always_on_top;
            }
#endif
            glfwSetWindowAttrib(window_, GLFW_FLOATING,
                                always_on_top ? GLFW_TRUE : GLFW_FALSE);
            return true;
        }
        bool IsAlwaysOnTop() const {
#if defined(_WIN32)
            if (window_) {
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    return (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) &
                            WS_EX_TOPMOST) != 0;
                }
            }
#endif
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

        bool SetActivationPolicy(WindowActivationPolicy policy) {
            if (!window_) return false;
            if (policy == activation_policy_) return true;
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            SetLastError(ERROR_SUCCESS);
            const LONG_PTR current =
                GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (current == 0 && GetLastError() != ERROR_SUCCESS) {
                return false;
            }
            const LONG_PTR desired =
                policy == WindowActivationPolicy::NeverActivate
                    ? current | WS_EX_NOACTIVATE
                    : current & ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE);
            if (desired != current) {
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR previous =
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, desired);
                if (previous == 0 && GetLastError() != ERROR_SUCCESS) {
                    return false;
                }
                if (!SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                                  SWP_FRAMECHANGED | SWP_NOMOVE |
                                      SWP_NOSIZE | SWP_NOZORDER |
                                      SWP_NOACTIVATE)) {
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, current);
                    return false;
                }
            }
            activation_policy_ = policy;
            if (policy == WindowActivationPolicy::NeverActivate &&
                IsVisible()) {
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                SetWindowPos(
                    hwnd, IsAlwaysOnTop() ? HWND_TOPMOST : HWND_TOP,
                    0, 0, 0, 0,
                    SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                        SWP_SHOWWINDOW);
            }
            return ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) &
                     WS_EX_NOACTIVATE) != 0) ==
                   (policy == WindowActivationPolicy::NeverActivate);
#else
            if (policy == WindowActivationPolicy::NeverActivate) {
                return false;
            }
            activation_policy_ = policy;
            return true;
#endif
        }

        WindowActivationPolicy GetActivationPolicy() const {
            return activation_policy_;
        }

        std::optional<WindowBounds> GetBounds() const {
            if (!window_) return std::nullopt;
            WindowBounds bounds;
            glfwGetWindowPos(window_, &bounds.x, &bounds.y);
            glfwGetWindowSize(window_, &bounds.width, &bounds.height);
            if (bounds.width <= 0 || bounds.height <= 0) {
                return std::nullopt;
            }
            return bounds;
        }

        bool SetBounds(const WindowBounds& bounds) {
            if (!window_ || bounds.width <= 0 || bounds.height <= 0 ||
                mode_ != WindowMode::Windowed ||
                desktop_integration_ != DesktopIntegrationMode::Normal) {
                return false;
            }
            glfwSetWindowSize(window_, bounds.width, bounds.height);
            glfwSetWindowPos(window_, bounds.x, bounds.y);
#if defined(_WIN32)
            if (activation_policy_ == WindowActivationPolicy::NeverActivate) {
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                                     SWP_NOACTIVATE);
                }
            }
#endif
            const auto applied = GetBounds();
            if (!applied || *applied != bounds) {
                return false;
            }
            windowed_x_ = bounds.x;
            windowed_y_ = bounds.y;
            windowed_width_ = bounds.width;
            windowed_height_ = bounds.height;
            return true;
        }

        std::vector<DisplayInfo> GetDisplays() const {
            std::vector<DisplayInfo> displays;
            if (!window_) return displays;
            int count = 0;
            GLFWmonitor** monitors = glfwGetMonitors(&count);
            if (!monitors || count <= 0) return displays;
            displays.reserve(static_cast<std::size_t>(count));
            GLFWmonitor* primary = glfwGetPrimaryMonitor();
            for (int i = 0; i < count; ++i) {
                GLFWmonitor* monitor = monitors[i];
                if (!monitor) continue;
                DisplayInfo info;
                const char* name = glfwGetMonitorName(monitor);
                info.name = name ? name : "Display";
                int x = 0;
                int y = 0;
                glfwGetMonitorPos(monitor, &x, &y);
                const GLFWvidmode* video_mode = glfwGetVideoMode(monitor);
                info.bounds = {
                    .x = x,
                    .y = y,
                    .width = video_mode ? video_mode->width : 0,
                    .height = video_mode ? video_mode->height : 0,
                };
                glfwGetMonitorWorkarea(
                    monitor, &info.work_area.x, &info.work_area.y,
                    &info.work_area.width, &info.work_area.height);
                glfwGetMonitorContentScale(
                    monitor, &info.content_scale_x, &info.content_scale_y);
                if (!std::isfinite(info.content_scale_x) ||
                    info.content_scale_x <= 0.0f) {
                    info.content_scale_x = 1.0f;
                }
                if (!std::isfinite(info.content_scale_y) ||
                    info.content_scale_y <= 0.0f) {
                    info.content_scale_y = 1.0f;
                }
                info.primary = monitor == primary;
#if defined(_WIN32)
                if (const char* native_monitor =
                        glfwGetWin32Monitor(monitor)) {
                    info.id = native_monitor;
                }
#endif
                if (info.id.empty()) {
                    info.id = info.name + ":" + std::to_string(i) + ":" +
                              std::to_string(info.bounds.x) + ":" +
                              std::to_string(info.bounds.y);
                }
                displays.push_back(std::move(info));
            }
            return displays;
        }

        bool SetVisible(bool visible) {
            if (!window_) return false;
            if (visible) {
#if defined(_WIN32)
                if (activation_policy_ ==
                    WindowActivationPolicy::NeverActivate) {
                    HWND hwnd = glfwGetWin32Window(window_);
                    if (!hwnd) return false;
                    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                    SetWindowPos(
                        hwnd, IsAlwaysOnTop() ? HWND_TOPMOST : HWND_TOP,
                        0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                            SWP_SHOWWINDOW);
                } else {
                    glfwShowWindow(window_);
                }
#else
                glfwShowWindow(window_);
#endif
            } else {
                glfwHideWindow(window_);
            }
            return IsVisible() == visible;
        }

        bool IsVisible() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_VISIBLE);
        }

        bool IsMinimized() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_ICONIFIED);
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
                struct Search {
                    HWND def_view_host = nullptr;
                    HWND sibling_worker = nullptr;
                } search;
                EnumWindows([](HWND top, LPARAM data) -> BOOL {
                    HWND def_view = FindWindowExW(top, nullptr,
                                                  L"SHELLDLL_DefView", nullptr);
                    if (!def_view) return TRUE;
                    auto* result = reinterpret_cast<Search*>(data);
                    result->def_view_host = top;
                    result->sibling_worker = FindWindowExW(
                        nullptr, top, L"WorkerW", nullptr);
                    return FALSE;
                }, reinterpret_cast<LPARAM>(&search));
                const auto usable_desktop_host = [](HWND candidate) {
                    if (!candidate || !IsWindowVisible(candidate)) {
                        return false;
                    }
                    RECT client{};
                    return GetClientRect(candidate, &client) &&
                           client.right > client.left &&
                           client.bottom > client.top;
                };
                // Windows 10 commonly creates a top-level WorkerW immediately
                // behind the icon host. Current Windows 11 builds may instead
                // create the full-screen WorkerW as a child of Progman. Search
                // both shapes and reject the many hidden, tiny WorkerW windows
                // owned by unrelated shell components.
                HWND worker = usable_desktop_host(search.sibling_worker)
                    ? search.sibling_worker : nullptr;
                if (!worker && search.def_view_host) {
                    HWND child_worker = FindWindowExW(
                        search.def_view_host, nullptr, L"WorkerW", nullptr);
                    if (usable_desktop_host(child_worker)) {
                        worker = child_worker;
                    }
                }
                HWND host = worker ? worker :
                    (search.def_view_host ? search.def_view_host : progman);
                RECT bounds{};
                if (!GetClientRect(host, &bounds)) return false;
                const HWND previous_parent = GetParent(hwnd);
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR previous_style =
                    GetWindowLongPtrW(hwnd, GWL_STYLE);
                if (previous_style == 0 &&
                    GetLastError() != ERROR_SUCCESS) return false;
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR previous_ex_style =
                    GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                if (previous_ex_style == 0 &&
                    GetLastError() != ERROR_SUCCESS) return false;
                glfwGetWindowPos(window_, &windowed_x_, &windowed_y_);
                glfwGetWindowSize(window_, &windowed_width_, &windowed_height_);
                const auto rollback = [&]() {
                    SetParent(hwnd, previous_parent);
                    SetWindowLongPtrW(hwnd, GWL_STYLE, previous_style);
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, previous_ex_style);
                    SetWindowPos(hwnd, nullptr, windowed_x_, windowed_y_,
                                 std::max(windowed_width_, 1),
                                 std::max(windowed_height_, 1),
                                 SWP_FRAMECHANGED | SWP_NOZORDER |
                                     SWP_SHOWWINDOW);
                };
                SetLastError(ERROR_SUCCESS);
                const HWND previous = SetParent(hwnd, host);
                if (!previous && GetLastError() != ERROR_SUCCESS) return false;
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR old_style = SetWindowLongPtrW(
                    hwnd, GWL_STYLE,
                    (previous_style &
                     ~(WS_OVERLAPPEDWINDOW | WS_POPUP)) |
                        WS_CHILD | WS_VISIBLE);
                if (old_style == 0 && GetLastError() != ERROR_SUCCESS) {
                    rollback();
                    return false;
                }
                // A dedicated WorkerW is already behind desktop icons. Keep
                // our child at the top of that host; HWND_BOTTOM can place it
                // behind another full-size child and make it disappear. The
                // Progman fallback still belongs at the bottom of its host.
                const HWND insert_after = worker ? HWND_TOP : HWND_BOTTOM;
                if (!SetWindowPos(hwnd, insert_after, 0, 0,
                                  bounds.right - bounds.left,
                                  bounds.bottom - bounds.top,
                                  SWP_FRAMECHANGED | SWP_SHOWWINDOW)) {
                    rollback();
                    return false;
                }
                ShowWindow(hwnd, SW_SHOWNA);
                RedrawWindow(host, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                desktop_previous_parent_ = previous_parent;
                desktop_previous_style_ = previous_style;
                desktop_previous_ex_style_ = previous_ex_style;
                LOG_INFO("Window attached to desktop {} host",
                         worker ? "WorkerW" :
                             (search.def_view_host
                                  ? "SHELLDLL_DefView fallback"
                                  : "Progman fallback"));
            } else {
                const HWND desktop_host = GetParent(hwnd);
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR desktop_style =
                    GetWindowLongPtrW(hwnd, GWL_STYLE);
                if (desktop_style == 0 &&
                    GetLastError() != ERROR_SUCCESS) return false;
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR desktop_ex_style =
                    GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                if (desktop_ex_style == 0 &&
                    GetLastError() != ERROR_SUCCESS) return false;
                const auto restore_desktop_child = [&]() {
                    SetParent(hwnd, desktop_host);
                    SetWindowLongPtrW(hwnd, GWL_STYLE, desktop_style);
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, desktop_ex_style);
                };
                SetLastError(ERROR_SUCCESS);
                const HWND previous = SetParent(hwnd, desktop_previous_parent_);
                if (!previous && GetLastError() != ERROR_SUCCESS) return false;
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR old_style = SetWindowLongPtrW(
                    hwnd, GWL_STYLE,
                    desktop_previous_style_ != 0
                        ? desktop_previous_style_
                        : (config_.decorated ? WS_OVERLAPPEDWINDOW : WS_POPUP));
                if (old_style == 0 && GetLastError() != ERROR_SUCCESS) {
                    restore_desktop_child();
                    return false;
                }
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR old_ex_style = SetWindowLongPtrW(
                    hwnd, GWL_EXSTYLE, desktop_previous_ex_style_);
                if (old_ex_style == 0 && GetLastError() != ERROR_SUCCESS) {
                    restore_desktop_child();
                    return false;
                }
                if (!SetWindowPos(hwnd, nullptr, windowed_x_, windowed_y_,
                                  std::max(windowed_width_, 1),
                                  std::max(windowed_height_, 1),
                                  SWP_FRAMECHANGED | SWP_NOZORDER |
                                      SWP_SHOWWINDOW)) {
                    restore_desktop_child();
                    return false;
                }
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
            if ((!config.menu_items.empty() ||
                 config.primary_command_id != 0) &&
                !config.command_callback) {
                return false;
            }
            std::unordered_set<uint32_t> command_ids;
            for (const TrayMenuItem& item : config.menu_items) {
                if (item.type == TrayMenuItemType::Separator) continue;
                if (item.id == 0 || item.id > 0xEFFFu ||
                    !command_ids.insert(item.id).second) {
                    return false;
                }
            }
            config_.tray_icon = config;
            if (!config.visible && !tray_icon_visible_ &&
                !original_window_proc_) {
                return true;
            }
            if (!EnsureWindowSubclass()) {
                return false;
            }
            if (taskbar_created_message_ == 0) {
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
            const std::wstring tooltip = Utf8ToWide(config.tooltip);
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

        std::optional<UserAttentionState>
        QueryUserAttentionState() const {
#if defined(_WIN32)
            QUERY_USER_NOTIFICATION_STATE native_state =
                QUNS_ACCEPTS_NOTIFICATIONS;
            if (FAILED(SHQueryUserNotificationState(&native_state))) {
                return std::nullopt;
            }
            switch (native_state) {
            case QUNS_ACCEPTS_NOTIFICATIONS:
                return UserAttentionState::Available;
            case QUNS_PRESENTATION_MODE:
                return UserAttentionState::Presentation;
            case QUNS_RUNNING_D3D_FULL_SCREEN:
                return UserAttentionState::FullscreenApplication;
            case QUNS_NOT_PRESENT:
                return UserAttentionState::NotPresent;
            case QUNS_BUSY:
            case QUNS_QUIET_TIME:
            case QUNS_APP:
                return UserAttentionState::Busy;
            default:
                return std::nullopt;
            }
#else
            return std::nullopt;
#endif
        }

        std::optional<SystemPowerStatus>
        QuerySystemPowerStatus() const {
#if defined(_WIN32)
            SYSTEM_POWER_STATUS native_status{};
            if (!::GetSystemPowerStatus(&native_status)) {
                return std::nullopt;
            }
            const bool battery_present =
                native_status.BatteryFlag != 128 &&
                native_status.BatteryFlag != 255;
            const int battery_percent =
                battery_present &&
                        native_status.BatteryLifePercent != 255
                    ? static_cast<int>(
                          native_status.BatteryLifePercent)
                    : -1;
            return SystemPowerStatus{
                .external_power = native_status.ACLineStatus == 1,
                .battery_present = battery_present,
                .battery_percent = battery_percent,
                .battery_saver = native_status.SystemStatusFlag != 0,
                .low_battery =
                    battery_present &&
                    (((native_status.BatteryFlag & 2u) != 0) ||
                     ((native_status.BatteryFlag & 4u) != 0) ||
                     (battery_percent >= 0 && battery_percent <= 20)),
            };
#else
            return std::nullopt;
#endif
        }

#if defined(_WIN32)
        static constexpr UINT kTrayCallbackMessage = WM_APP + 0x36u;

        bool EnsureWindowSubclass() {
            if (original_window_proc_) return true;
            if (!window_) return false;
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd || !SetPropW(hwnd, L"LeisureWindowImpl", this)) {
                return false;
            }
            SetLastError(ERROR_SUCCESS);
            original_window_proc_ = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(hwnd, GWLP_WNDPROC,
                    reinterpret_cast<LONG_PTR>(&ShellWindowProc)));
            if (!original_window_proc_ && GetLastError() != ERROR_SUCCESS) {
                RemovePropW(hwnd, L"LeisureWindowImpl");
                return false;
            }
            return original_window_proc_ != nullptr;
        }

        void ApplyTextInputArea(HWND hwnd) const {
            HIMC context = ImmGetContext(hwnd);
            if (!context) return;

            COMPOSITIONFORM composition{};
            CANDIDATEFORM candidate{};
            candidate.dwIndex = 0;
            if (text_input_area_) {
                const TextInputArea& area = *text_input_area_;
                const LONG caret_x = static_cast<LONG>(
                    area.x + area.cursor_offset);
                const LONG field_bottom = static_cast<LONG>(
                    area.y + area.height);

                composition.dwStyle = CFS_POINT;
                composition.ptCurrentPos = {
                    caret_x, static_cast<LONG>(area.y)};
                candidate.dwStyle = CFS_EXCLUDE;
                candidate.ptCurrentPos = {caret_x, field_bottom};
                candidate.rcArea = {
                    static_cast<LONG>(area.x),
                    static_cast<LONG>(area.y),
                    static_cast<LONG>(area.x + area.width),
                    field_bottom,
                };
            } else {
                composition.dwStyle = CFS_DEFAULT;
                candidate.dwStyle = CFS_DEFAULT;
            }
            ImmSetCompositionWindow(context, &composition);
            ImmSetCandidateWindow(context, &candidate);
            ImmReleaseContext(hwnd, context);
        }

        void EmitImeComposition(HWND hwnd, LPARAM flags) {
            if (!text_composition_callback_) return;
            if ((flags & GCS_COMPSTR) == 0) {
                if ((flags & GCS_RESULTSTR) != 0) {
                    text_composition_callback_(TextCompositionEvent{
                        .type = TextCompositionEventType::Cancel,
                    });
                }
                return;
            }
            HIMC context = ImmGetContext(hwnd);
            if (!context) return;
            const LONG byte_count = ImmGetCompositionStringW(
                context, GCS_COMPSTR, nullptr, 0);
            std::wstring composition;
            if (byte_count > 0) {
                composition.resize(
                    static_cast<std::size_t>(byte_count) / sizeof(wchar_t));
                const LONG copied = ImmGetCompositionStringW(
                    context, GCS_COMPSTR, composition.data(), byte_count);
                if (copied != byte_count) composition.clear();
            }
            ImmReleaseContext(hwnd, context);
            text_composition_callback_(TextCompositionEvent{
                .type = TextCompositionEventType::Update,
                .utf8 = WideToUtf8(composition),
            });
        }

        static LRESULT CALLBACK ShellWindowProc(HWND hwnd, UINT message,
                                                 WPARAM wparam,
                                                 LPARAM lparam) {
            auto* self = reinterpret_cast<Impl*>(
                GetPropW(hwnd, L"LeisureWindowImpl"));
            if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);
            if (message == WM_IME_COMPOSITION) {
                self->EmitImeComposition(hwnd, lparam);
            } else if (message == WM_IME_ENDCOMPOSITION &&
                       self->text_composition_callback_) {
                self->text_composition_callback_(TextCompositionEvent{
                    .type = TextCompositionEventType::Cancel,
                });
            }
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
                const uint32_t command_id =
                    self->config_.tray_icon.primary_command_id;
                const auto command_callback =
                    self->config_.tray_icon.command_callback;
                if (command_id != 0 && command_callback) {
                    command_callback(command_id);
                } else {
                    self->SetVisible(true);
                    if (self->activation_policy_ ==
                        WindowActivationPolicy::Normal) {
                        SetForegroundWindow(hwnd);
                    }
                }
                return 0;
            }
            if (message == kTrayCallbackMessage &&
                static_cast<UINT>(lparam) == WM_RBUTTONUP) {
                HMENU menu = CreatePopupMenu();
                if (menu) {
                    const bool data_driven =
                        !self->config_.tray_icon.menu_items.empty();
                    if (data_driven) {
                        for (const TrayMenuItem& item :
                             self->config_.tray_icon.menu_items) {
                            if (item.type ==
                                TrayMenuItemType::Separator) {
                                AppendMenuW(
                                    menu, MF_SEPARATOR, 0, nullptr);
                                continue;
                            }
                            UINT flags = MF_STRING;
                            if (!item.enabled) flags |= MF_GRAYED;
                            if (item.checked) flags |= MF_CHECKED;
                            const std::wstring label =
                                Utf8ToWide(item.label);
                            AppendMenuW(
                                menu, flags, item.id, label.c_str());
                        }
                    } else {
                        const std::wstring show = Utf8ToWide(
                            self->config_.tray_icon.show_label);
                        const std::wstring hide = Utf8ToWide(
                            self->config_.tray_icon.hide_label);
                        const std::wstring use_desktop = Utf8ToWide(
                            self->config_.tray_icon
                                .use_desktop_background_label);
                        const std::wstring leave_desktop = Utf8ToWide(
                            self->config_.tray_icon
                                .leave_desktop_background_label);
                        const std::wstring exit = Utf8ToWide(
                            self->config_.tray_icon.exit_label);
                        AppendMenuW(
                            menu, MF_STRING, 1,
                            IsWindowVisible(hwnd) ? hide.c_str()
                                                  : show.c_str());
                        AppendMenuW(
                            menu, MF_STRING, 2,
                            self->desktop_integration_ ==
                                    DesktopIntegrationMode::
                                        DesktopBackground
                                ? leave_desktop.c_str()
                                : use_desktop.c_str());
                        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                        AppendMenuW(
                            menu, MF_STRING, 3, exit.c_str());
                    }
                    POINT point{};
                    GetCursorPos(&point);
                    SetForegroundWindow(hwnd);
                    const UINT command = TrackPopupMenu(
                        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                        point.x, point.y, 0, hwnd, nullptr);
                    DestroyMenu(menu);
                    PostMessageW(hwnd, WM_NULL, 0, 0);
                    if (data_driven && command != 0) {
                        const auto command_callback =
                            self->config_.tray_icon.command_callback;
                        if (command_callback) {
                            command_callback(command);
                        }
                    } else if (command == 1) {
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
            const LRESULT result = CallWindowProcW(
                self->original_window_proc_, hwnd, message, wparam, lparam);
            if (message == WM_IME_STARTCOMPOSITION ||
                message == WM_INPUTLANGCHANGE ||
                (message == WM_IME_NOTIFY &&
                 (wparam == IMN_OPENCANDIDATE ||
                  wparam == IMN_CHANGECANDIDATE))) {
                self->ApplyTextInputArea(hwnd);
            }
            return result;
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

        void SetTextCompositionCallback(
            std::function<void(const TextCompositionEvent&)> callback) {
            text_composition_callback_ = std::move(callback);
        }

        void SetTextInputArea(std::optional<TextInputArea> area) {
            if (area) {
                area->width = std::max(1, area->width);
                area->height = std::max(1, area->height);
                area->cursor_offset = std::clamp(
                    area->cursor_offset, 0, area->width);
            }
            if (text_input_area_ == area) return;
            text_input_area_ = std::move(area);
#if defined(_WIN32)
            if (window_) {
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    ApplyTextInputArea(hwnd);
                }
            }
#endif
        }

        void SetTextInputActive(bool active) {
            if (text_input_active_ == active) return;
#if defined(_WIN32)
            if (window_) {
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    if (active) {
                        if (default_ime_context_) {
                            ImmAssociateContext(hwnd, default_ime_context_);
                        }
                    } else {
                        if (HIMC context = ImmGetContext(hwnd)) {
                            ImmNotifyIME(
                                context, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
                            ImmNotifyIME(
                                context, NI_CLOSECANDIDATE, 0, 0);
                            ImmReleaseContext(hwnd, context);
                        }
                        ImmAssociateContext(hwnd, nullptr);
                    }
                }
            }
#endif
            text_input_active_ = active;
            if (active) {
#if defined(_WIN32)
                if (window_) {
                    if (HWND hwnd = glfwGetWin32Window(window_)) {
                        ApplyTextInputArea(hwnd);
                    }
                }
#endif
            } else if (text_composition_callback_) {
                text_composition_callback_(TextCompositionEvent{
                    .type = TextCompositionEventType::Cancel,
                });
            }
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
        std::function<void(const TextCompositionEvent&)>
            text_composition_callback_;
        std::optional<TextInputArea> text_input_area_;
        // Preserve GLFW's historical always-active text input until a caller
        // explicitly starts/stops editor input through the new contract.
        bool text_input_active_ = true;
        WindowActivationPolicy activation_policy_ =
            WindowActivationPolicy::Normal;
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
        HIMC default_ime_context_ = nullptr;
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

    bool GLFWWindow::SetTitle(std::string_view title) {
        return impl_->SetTitle(title);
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
    bool GLFWWindow::SetActivationPolicy(WindowActivationPolicy policy) {
        return impl_->SetActivationPolicy(policy);
    }
    WindowActivationPolicy GLFWWindow::GetActivationPolicy() const {
        return impl_->GetActivationPolicy();
    }
    std::optional<WindowBounds> GLFWWindow::GetBounds() const {
        return impl_->GetBounds();
    }
    bool GLFWWindow::SetBounds(const WindowBounds& bounds) {
        return impl_->SetBounds(bounds);
    }
    std::vector<DisplayInfo> GLFWWindow::GetDisplays() const {
        return impl_->GetDisplays();
    }
    bool GLFWWindow::SetVisible(bool visible) {
        return impl_->SetVisible(visible);
    }
    bool GLFWWindow::IsVisible() const { return impl_->IsVisible(); }
    bool GLFWWindow::IsMinimized() const { return impl_->IsMinimized(); }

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
    std::optional<UserAttentionState>
    GLFWWindow::QueryUserAttentionState() const {
        return impl_->QueryUserAttentionState();
    }
    std::optional<SystemPowerStatus>
    GLFWWindow::QuerySystemPowerStatus() const {
        return impl_->QuerySystemPowerStatus();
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

    void GLFWWindow::SetTextCompositionCallback(
        std::function<void(const TextCompositionEvent&)> callback) {
        impl_->SetTextCompositionCallback(std::move(callback));
    }

    void GLFWWindow::SetTextInputArea(
        std::optional<TextInputArea> area) {
        impl_->SetTextInputArea(std::move(area));
    }

    void GLFWWindow::SetTextInputActive(bool active) {
        impl_->SetTextInputActive(active);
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
