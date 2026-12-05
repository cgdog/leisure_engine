#include "glfw_window.h"
#include "../../startup_trace.h"
#include "../../session_display_policy.h"
#include "framebuffer_transparency_transaction.h"
#include "mouse_passthrough_verification.h"
#include "startup_topmost_lease.h"
#include "window_reveal_cloak_transaction.h"
#include "window_reveal_external_cover_transaction.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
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
#include <dwmapi.h>
#include <windows.h>
#include <imm.h>
#include <shellapi.h>
#endif
#include <leisure/core/logger.h>

namespace leisure {
    namespace {
#if defined(_WIN32)
        // GUID_SESSION_DISPLAY_STATUS, as defined by WinNT.h. Keep the
        // constant private; no native GUID or notification handle enters API.
        constexpr GUID kSessionDisplayStatusGuid{0x2b84c20e, 0xad23, 0x4ddf,
            {0x93, 0xdb, 0x05, 0xff, 0xbd, 0x7e, 0xfc, 0xa5}};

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

        std::optional<bool> ReadNativeMousePassthrough(HWND window) {
            if (!window) return std::nullopt;
            SetLastError(ERROR_SUCCESS);
            const LONG_PTR ex_style =
                GetWindowLongPtrW(window, GWL_EXSTYLE);
            if (ex_style == 0 && GetLastError() != ERROR_SUCCESS) {
                return std::nullopt;
            }
            return (ex_style & static_cast<LONG_PTR>(WS_EX_TRANSPARENT)) != 0;
        }

        bool ApplyNativeFramebufferTransparency(HWND window, bool enabled) {
            if (!window) return false;
            DWM_BLURBEHIND blur{};
            blur.dwFlags = DWM_BB_ENABLE;
            blur.fEnable = enabled ? TRUE : FALSE;
            HRGN region = nullptr;
            if (enabled) {
                region = CreateRectRgn(0, 0, -1, -1);
                if (!region) return false;
                blur.dwFlags |= DWM_BB_BLURREGION;
                blur.hRgnBlur = region;
            }
            const HRESULT result = DwmEnableBlurBehindWindow(window, &blur);
            if (region) DeleteObject(region);
            return SUCCEEDED(result);
        }

        struct DesktopHost {
            HWND window = nullptr;
            bool dedicated_worker = false;
        };

        bool IsUsableDesktopHost(HWND window) {
            RECT client{};
            return window && IsWindow(window) && IsWindowVisible(window) &&
                GetClientRect(window, &client) &&
                client.right > client.left && client.bottom > client.top;
        }

        bool IsWallpaperWorker(HWND window, HWND icon_host,
                               DWORD shell_process_id) {
            if (!IsUsableDesktopHost(window) ||
                FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr)) {
                return false;
            }
            DWORD process_id = 0;
            GetWindowThreadProcessId(window, &process_id);
            if (process_id != shell_process_id) return false;
            RECT worker_bounds{};
            RECT desktop_bounds{};
            if (!GetClientRect(window, &worker_bounds) ||
                !GetClientRect(icon_host, &desktop_bounds)) return false;
            MapWindowPoints(window, HWND_DESKTOP,
                            reinterpret_cast<POINT*>(&worker_bounds), 2);
            MapWindowPoints(icon_host, HWND_DESKTOP,
                            reinterpret_cast<POINT*>(&desktop_bounds), 2);
            // Explorer also owns visible WorkerWs for other shell surfaces.
            // A wallpaper host must cover the desktop icon host, not merely
            // have a nonempty (possibly tiny) client rectangle.
            return worker_bounds.left <= desktop_bounds.left &&
                worker_bounds.top <= desktop_bounds.top &&
                worker_bounds.right >= desktop_bounds.right &&
                worker_bounds.bottom >= desktop_bounds.bottom;
        }

        DesktopHost FindDesktopHost(bool request_worker) {
            const HWND progman = FindWindowW(L"Progman", nullptr);
            if (!progman) return {};
            DWORD shell_process_id = 0;
            GetWindowThreadProcessId(progman, &shell_process_id);
            if (request_worker) {
                DWORD_PTR ignored = 0;
                SendMessageTimeoutW(progman, 0x052Cu, 0, 0,
                                    SMTO_ABORTIFHUNG, 1000, &ignored);
            }
            struct Search {
                HWND def_view_host = nullptr;
                HWND sibling_worker = nullptr;
                DWORD shell_process_id = 0;
            } search;
            search.shell_process_id = shell_process_id;
            EnumWindows([](HWND top, LPARAM data) -> BOOL {
                auto* result = reinterpret_cast<Search*>(data);
                wchar_t class_name[32]{};
                DWORD process_id = 0;
                GetWindowThreadProcessId(top, &process_id);
                if (process_id != result->shell_process_id ||
                    !GetClassNameW(top, class_name, 32) ||
                    (std::wstring_view(class_name) != L"Progman" &&
                     std::wstring_view(class_name) != L"WorkerW")) {
                    return TRUE;
                }
                // File Explorer folders also contain SHELLDLL_DefView. Only
                // Explorer's actual desktop container establishes this layout.
                if (!FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) {
                    return TRUE;
                }
                result->def_view_host = top;
                for (HWND worker = FindWindowExW(
                         nullptr, top, L"WorkerW", nullptr);
                     worker;
                     worker = FindWindowExW(
                         nullptr, worker, L"WorkerW", nullptr)) {
                    if (IsWallpaperWorker(
                            worker, top, result->shell_process_id)) {
                        result->sibling_worker = worker;
                        break;
                    }
                }
                return FALSE;
            }, reinterpret_cast<LPARAM>(&search));
            if (search.sibling_worker) return {search.sibling_worker, true};
            // Windows 11 can keep its wallpaper WorkerW below Progman rather
            // than beside the icon host, as on Windows 10. Hidden workers can
            // survive a wallpaper transition; skip them when finding the live
            // host instead of treating a still-valid HWND as a healthy host.
            for (HWND parent : {search.def_view_host, progman}) {
                if (!parent) continue;
                for (HWND worker = FindWindowExW(
                         parent, nullptr, L"WorkerW", nullptr);
                     worker;
                     worker = FindWindowExW(
                         parent, worker, L"WorkerW", nullptr)) {
                    if (IsWallpaperWorker(worker,
                            search.def_view_host ? search.def_view_host
                                                 : progman,
                            shell_process_id)) return {worker, true};
                }
            }
            if (IsUsableDesktopHost(search.def_view_host)) {
                return {search.def_view_host, false};
            }
            return IsUsableDesktopHost(progman)
                ? DesktopHost{progman, false} : DesktopHost{};
        }

        bool ResolveDesktopHostBounds(HWND host,
                                      DesktopBackgroundExtent extent,
                                      RECT* bounds) {
            RECT client{};
            if (!bounds || !GetClientRect(host, &client)) return false;
            if (extent == DesktopBackgroundExtent::VirtualDesktop) {
                *bounds = client;
                return true;
            }
            if (extent != DesktopBackgroundExtent::PrimaryDisplay) return false;
            // Use native monitor geometry in the same DPI-aware thread as
            // SetWindowPos, then map screen coordinates into the shell host.
            // Public logical DisplayInfo values must not be scaled a second
            // time; this also handles a host whose origin is on a left screen.
            const HMONITOR monitor = MonitorFromPoint(
                POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
            MONITORINFO info{};
            info.cbSize = sizeof(info);
            if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
            RECT primary = info.rcMonitor;
            SetLastError(ERROR_SUCCESS);
            if (!MapWindowPoints(HWND_DESKTOP, host,
                                 reinterpret_cast<POINT*>(&primary), 2) &&
                GetLastError() != ERROR_SUCCESS) return false;
            // Never silently broaden a primary-screen request or crop it to
            // an unsuitable shell surface.
            if (primary.left < client.left || primary.top < client.top ||
                primary.right > client.right || primary.bottom > client.bottom ||
                primary.right <= primary.left || primary.bottom <= primary.top)
                return false;
            *bounds = primary;
            return true;
        }

        bool DesktopChildMatchesHost(HWND window, DesktopHost host,
                                     DesktopBackgroundExtent extent) {
            if (!IsUsableDesktopHost(host.window) ||
                GetParent(window) != host.window) return false;
            const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
            if ((style & WS_CHILD) == 0) return false;
            RECT host_bounds{};
            RECT child_bounds{};
            if (!ResolveDesktopHostBounds(host.window, extent, &host_bounds) ||
                !GetWindowRect(window, &child_bounds)) return false;
            MapWindowPoints(HWND_DESKTOP, host.window,
                            reinterpret_cast<POINT*>(&child_bounds), 2);
            if (!EqualRect(&host_bounds, &child_bounds)) return false;
            // Only visible siblings can cover the wallpaper or desktop icons.
            DWORD application_process_id = 0;
            DWORD shell_process_id = 0;
            GetWindowThreadProcessId(window, &application_process_id);
            GetWindowThreadProcessId(host.window, &shell_process_id);
            const UINT direction = host.dedicated_worker
                ? GW_HWNDPREV : GW_HWNDNEXT;
            for (HWND sibling = GetWindow(window, direction); sibling;
                 sibling = GetWindow(sibling, direction)) {
                DWORD sibling_process_id = 0;
                GetWindowThreadProcessId(sibling, &sibling_process_id);
                // Repair shell/app children without periodically competing
                // for the top spot with another wallpaper application's HWND.
                if ((sibling_process_id == shell_process_id ||
                     sibling_process_id == application_process_id) &&
                    IsWindowVisible(sibling)) return false;
            }
            return true;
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
            startup_topmost_lease_state_.logical_always_on_top =
                config.always_on_top;
        }

        /**
         * @brief Destroys the implementation and cleans up GLFW resources.
         */
        ~Impl() {
#if defined(_WIN32)
            // Also covers failures after subclass/notification registration.
            UnregisterSessionDisplayNotification();
#endif
            if ((first_present_reveal_external_cover_state_.prepared ||
                 first_present_reveal_external_cover_state_.
                     visible_under_cover) &&
                !CancelFirstPresentReveal()) {
                LOG_ERROR("Destroying the native window with an incomplete "
                          "external-cover reveal transaction");
            }
#if defined(_WIN32)
            if (window_ && startup_topmost_lease_state_.lease_active) {
                HWND hwnd = glfwGetWin32Window(window_);
                if (hwnd) {
                    auto operations = MakeStartupTopmostLeaseOperations(hwnd);
                    (void)detail::MaintainStartupTopmostLease(
                        startup_topmost_lease_state_,
                        detail::StartupTopmostLeaseLifecycle::Shutdown,
                        operations);
                }
            }
            // A partially armed startup reveal must be made fail-closed before
            // any shell integration is removed. Cancel re-establishes the app
            // cloak when necessary, rolls back tray/desktop state while that
            // barrier is active, then hides and clears the cloak.
            if ((first_present_reveal_cloak_state_.owns_app_cloak ||
                 first_present_reveal_cloak_state_.prepared ||
                 first_present_reveal_cloak_state_.exposure_armed) &&
                !CancelFirstPresentReveal()) {
                LOG_ERROR("Destroying the native window with an incomplete "
                          "startup reveal transaction");
            }
            if (tray_icon_visible_) {
                SetTrayIcon({});
            }
            DestroyTrayOwnerWindow();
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
#if !defined(_WIN32)
            if (config_.first_present_reveal_mode ==
                FirstPresentRevealMode::ExternalOpaqueCover) {
                LOG_ERROR("External opaque-cover startup is supported only "
                          "by the Windows desktop implementation");
                return false;
            }
#endif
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
            RegisterSessionDisplayNotification();
            if (glfwGetWindowAttrib(
                    window_, GLFW_TRANSPARENT_FRAMEBUFFER) == GLFW_TRUE) {
                HWND native_window = glfwGetWin32Window(window_);
                if (!detail::ApplyFramebufferTransparencyTransaction(
                        config_.transparent, transparent_enabled_,
                        [native_window](bool enabled) {
                            return ApplyNativeFramebufferTransparency(
                                native_window, enabled);
                        })) {
                    native_transparency_policy_valid_ = false;
                    LOG_ERROR("Failed to apply the initial Windows framebuffer "
                              "transparency policy");
                    return false;
                }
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
#if defined(_WIN32)
            if (HWND native_window = glfwGetWin32Window(window_)) {
                startup_topmost_lease_state_.effective_topmost =
                    ReadNativeTopmost(native_window);
                if (!startup_topmost_lease_state_.effective_topmost ||
                    *startup_topmost_lease_state_.effective_topmost !=
                        startup_topmost_lease_state_.logical_always_on_top) {
                    LOG_ERROR("Initial native always-on-top state did not "
                              "match the logical window configuration");
                    return false;
                }
            }
#endif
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
#if defined(_WIN32)
            if (shell_restart_pending_ &&
                GetTickCount64() >= shell_next_retry_tick_) {
                tray_icon_visible_ = false;
                shell_restart_pending_ = config_.tray_icon.visible &&
                    !SetTrayIcon(config_.tray_icon);
                shell_next_retry_tick_ = GetTickCount64() + 500;
            }
            MaintainDesktopHost();
            if (window_) {
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    const auto lifecycle = ShouldClose()
                        ? detail::StartupTopmostLeaseLifecycle::Shutdown
                        : !IsVisible()
                            ? detail::StartupTopmostLeaseLifecycle::Hidden
                            : IsMinimized()
                                ? detail::StartupTopmostLeaseLifecycle::Minimized
                                : detail::StartupTopmostLeaseLifecycle::Visible;
                    auto operations = MakeStartupTopmostLeaseOperations(hwnd);
                    const bool maintained = detail::MaintainStartupTopmostLease(
                        startup_topmost_lease_state_,
                        lifecycle, operations);
                    if (!maintained &&
                        startup_topmost_lease_state_.lease_active &&
                        !startup_topmost_lease_maintenance_warning_emitted_) {
                        LOG_WARN("Failed to verify startup topmost lease; "
                                 "the event pump will retry without another "
                                 "focus request");
                        startup_topmost_lease_maintenance_warning_emitted_ =
                            true;
                    } else if (maintained) {
                        startup_topmost_lease_maintenance_warning_emitted_ =
                            false;
                    }
                }
            }
#endif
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
#if defined(_WIN32)
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    auto operations = MakeStartupTopmostLeaseOperations(hwnd);
                    (void)detail::MaintainStartupTopmostLease(
                        startup_topmost_lease_state_,
                        detail::StartupTopmostLeaseLifecycle::Shutdown,
                        operations);
                }
#endif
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
            const int requested = decorated ? GLFW_TRUE : GLFW_FALSE;
            if (glfwGetWindowAttrib(window_, GLFW_DECORATED) == requested) {
                return true;
            }
            glfwSetWindowAttrib(window_, GLFW_DECORATED,
                                requested);
            if (glfwGetWindowAttrib(window_, GLFW_DECORATED) != requested) {
                return false;
            }
            return true;
        }
        bool IsDecorated() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_DECORATED);
        }
        bool SetAlwaysOnTop(bool always_on_top) {
            if (!window_) return false;
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            auto operations = MakeStartupTopmostLeaseOperations(hwnd);
            return detail::SetStartupLogicalAlwaysOnTop(
                startup_topmost_lease_state_, always_on_top, operations);
#else
            glfwSetWindowAttrib(window_, GLFW_FLOATING,
                                always_on_top ? GLFW_TRUE : GLFW_FALSE);
            if (glfwGetWindowAttrib(window_, GLFW_FLOATING) !=
                (always_on_top ? GLFW_TRUE : GLFW_FALSE)) {
                return false;
            }
            startup_topmost_lease_state_.logical_always_on_top =
                always_on_top;
            startup_topmost_lease_state_.effective_topmost = always_on_top;
            return true;
#endif
        }
        bool IsAlwaysOnTop() const {
            return window_ &&
                startup_topmost_lease_state_.logical_always_on_top;
        }
        bool ShouldBeEffectivelyTopmost() const {
            return startup_topmost_lease_state_.logical_always_on_top ||
                startup_topmost_lease_state_.lease_active;
        }
        bool SetMousePassthrough(bool passthrough) {
            if (!window_) return false;
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            return detail::ApplyMousePassthroughWithNativeVerification(
                passthrough,
                [hwnd]() { return ReadNativeMousePassthrough(hwnd); },
                [this](bool requested) {
                    glfwSetWindowAttrib(
                        window_, GLFW_MOUSE_PASSTHROUGH,
                        requested ? GLFW_TRUE : GLFW_FALSE);
                });
#else
            glfwSetWindowAttrib(window_, GLFW_MOUSE_PASSTHROUGH,
                                passthrough ? GLFW_TRUE : GLFW_FALSE);
            return glfwGetWindowAttrib(window_, GLFW_MOUSE_PASSTHROUGH) ==
                   (passthrough ? GLFW_TRUE : GLFW_FALSE);
#endif
        }
        bool IsMousePassthrough() const {
            if (!window_) return false;
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            const std::optional<bool> native_state =
                ReadNativeMousePassthrough(hwnd);
            return native_state && *native_state;
#else
            return glfwGetWindowAttrib(window_, GLFW_MOUSE_PASSTHROUGH);
#endif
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
                    hwnd, ShouldBeEffectivelyTopmost() ? HWND_TOPMOST
                                                       : HWND_TOP,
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
                        hwnd, ShouldBeEffectivelyTopmost() ? HWND_TOPMOST
                                                           : HWND_TOP,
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
#if defined(_WIN32)
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    auto operations = MakeStartupTopmostLeaseOperations(hwnd);
                    if (!detail::MaintainStartupTopmostLease(
                            startup_topmost_lease_state_,
                            detail::StartupTopmostLeaseLifecycle::Hidden,
                            operations)) {
                        return false;
                    }
                }
#endif
            }
            return IsVisible() == visible;
        }

#if defined(_WIN32)
        auto MakeFirstPresentRevealCloakOperations(HWND hwnd) {
            return detail::WindowRevealCloakOperations{
                [this, hwnd]() { return ReadNativeCloakReasons(hwnd); },
                [hwnd](bool enabled) {
                    const BOOL value = enabled ? TRUE : FALSE;
                    return SUCCEEDED(DwmSetWindowAttribute(
                        hwnd, DWMWA_CLOAK, &value, sizeof(value)));
                },
                [this, hwnd]() {
                    // Stage the native show without activation. Normal windows
                    // receive their historical focus only after uncloak;
                    // NeverActivate windows never receive it.
                    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                    const BOOL positioned = SetWindowPos(
                        hwnd, ShouldBeEffectivelyTopmost() ? HWND_TOPMOST
                                                           : HWND_TOP,
                        0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                            SWP_SHOWWINDOW);
                    return positioned != FALSE &&
                           IsWindowVisible(hwnd) != FALSE;
                },
                [this, hwnd]() {
                    glfwHideWindow(window_);
                    if (IsWindowVisible(hwnd) == FALSE) return true;
                    ShowWindow(hwnd, SW_HIDE);
                    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                                     SWP_NOACTIVATE | SWP_HIDEWINDOW);
                    return IsWindowVisible(hwnd) == FALSE;
                },
                [hwnd]() { return IsWindowVisible(hwnd) != FALSE; },
                []() { return SUCCEEDED(DwmFlush()); },
            };
        }
#endif

        bool PrepareFirstPresentReveal() {
            if (!window_) return false;
            if (config_.first_present_reveal_mode ==
                FirstPresentRevealMode::ExternalOpaqueCover) {
                auto operations =
                    detail::WindowRevealExternalCoverOperations{
                        [this]() {
#if defined(_WIN32)
                            HWND hwnd = glfwGetWin32Window(window_);
                            if (!hwnd) return false;
                            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                            return SetWindowPos(
                                       hwnd,
                                       ShouldBeEffectivelyTopmost()
                                           ? HWND_TOPMOST
                                           : HWND_TOP,
                                       0, 0, 0, 0,
                                       SWP_NOMOVE | SWP_NOSIZE |
                                           SWP_NOACTIVATE | SWP_SHOWWINDOW) !=
                                       FALSE &&
                                   IsWindowVisible(hwnd) != FALSE;
#else
                            glfwShowWindow(window_);
                            return IsVisible();
#endif
                        },
                        []() { return true; },
                        [this]() { return SetVisible(false); },
                        [this]() { return IsVisible(); },
                        []() {
#if defined(_WIN32)
                            return SUCCEEDED(DwmFlush());
#else
                            return true;
#endif
                        },
                    };
                const auto result = detail::PrepareExternalCoverReveal(
                    first_present_reveal_external_cover_state_, operations);
                if (!result.succeeded) {
                    LOG_ERROR("Failed to prepare external-cover startup "
                              "reveal: {}",
                              detail::WindowRevealExternalCoverErrorName(
                                  result.error));
                }
                return result.succeeded;
            }
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            auto operations = MakeFirstPresentRevealCloakOperations(hwnd);
            const auto result = detail::PrepareFirstPresentRevealCloak(
                first_present_reveal_cloak_state_, operations);
            if (!result.succeeded) {
                LOG_ERROR(
                    "Failed to prepare DWM-cloaked startup reveal: {} "
                    "(cleanup={}, cleanup_error={})",
                    detail::WindowRevealCloakErrorName(result.error),
                    result.cleanup_succeeded,
                    detail::WindowRevealCloakErrorName(result.cleanup_error));
                return false;
            }
            const std::optional<uint32_t> reasons =
                ReadNativeCloakReasons(hwnd);
            LOG_INFO("DWM startup cloak prepared; DWM_CLOAKED_APP "
                     "readback=0x{:X}", reasons.value_or(0));
            return true;
#else
            return true;
#endif
        }

        bool RevealAfterFirstPresent() {
            if (!window_) return false;
            if (config_.first_present_reveal_mode ==
                FirstPresentRevealMode::ExternalOpaqueCover) {
                auto operations =
                    detail::WindowRevealExternalCoverOperations{
                        [this]() {
#if defined(_WIN32)
                            HWND hwnd = glfwGetWin32Window(window_);
                            if (!hwnd) return false;
                            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                            return IsWindowVisible(hwnd) != FALSE;
#else
                            glfwShowWindow(window_);
                            return IsVisible();
#endif
                        },
                        []() { return true; },
                        [this]() { return SetVisible(false); },
                        [this]() { return IsVisible(); },
                        []() {
#if defined(_WIN32)
                            return SUCCEEDED(DwmFlush());
#else
                            return true;
#endif
                        },
                    };
                const auto result = detail::CommitExternalCoverReveal(
                    first_present_reveal_external_cover_state_, operations);
#if defined(_WIN32)
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    detail::TraceStartupNativeWindowSnapshot(
                        "window.external_cover.commit.after_flush", hwnd,
                        startup_topmost_lease_state_.lease_active);
                }
#endif
                if (!result.succeeded) {
                    LOG_ERROR("Failed to commit external-cover startup "
                              "reveal: {}",
                              detail::WindowRevealExternalCoverErrorName(
                                  result.error));
                }
                return result.succeeded;
            }
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            auto operations = MakeFirstPresentRevealCloakOperations(hwnd);
            const auto result = detail::CommitFirstPresentRevealCloak(
                first_present_reveal_cloak_state_, operations);
            if (!result.succeeded) {
                LOG_ERROR(
                    "Failed to clear the DWM startup cloak: {} "
                    "(hidden_cleanup={}, cleanup_error={})",
                    detail::WindowRevealCloakErrorName(result.error),
                    result.cleanup_succeeded,
                    detail::WindowRevealCloakErrorName(result.cleanup_error));
                return false;
            }
            LOG_INFO("DWM startup cloak revealed; DWM_CLOAKED_APP "
                     "readback=0x0");
            if (activation_policy_ == WindowActivationPolicy::Normal) {
                glfwFocusWindow(window_);
            }
            return true;
#else
            return SetVisible(true);
#endif
        }

        bool AdoptStartupTopmostLease() {
#if defined(_WIN32)
            if (!window_ || config_.first_present_reveal_mode !=
                                FirstPresentRevealMode::ExternalOpaqueCover ||
                !IsVisible() || IsMinimized() ||
                desktop_integration_ != DesktopIntegrationMode::Normal) {
                return false;
            }
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            auto operations = MakeStartupTopmostLeaseOperations(hwnd);
            const bool adopted = detail::AdoptStartupTopmostLease(
                startup_topmost_lease_state_,
                activation_policy_ == WindowActivationPolicy::Normal,
                detail::StartupTopmostLeaseLifecycle::Visible, operations);
            if (adopted) {
                LOG_INFO(
                    "Startup topmost lease adopted (active={}, "
                    "logical_always_on_top={})",
                    startup_topmost_lease_state_.lease_active,
                    startup_topmost_lease_state_.logical_always_on_top);
            }
            detail::TraceStartupNativeWindowSnapshot(
                "window.external_cover.handoff.lease", hwnd,
                startup_topmost_lease_state_.lease_active);
            return adopted;
#else
            return false;
#endif
        }

        bool HasStartupTopmostLease() const {
            return startup_topmost_lease_state_.lease_active;
        }

        FirstPresentRevealArmResult ArmFirstPresentReveal() {
            if (!window_) return FirstPresentRevealArmResult::FatalFailure;
            if (config_.first_present_reveal_mode ==
                FirstPresentRevealMode::ExternalOpaqueCover) {
                auto operations =
                    detail::WindowRevealExternalCoverOperations{
                        [this]() {
#if defined(_WIN32)
                            HWND hwnd = glfwGetWin32Window(window_);
                            if (!hwnd) return false;
                            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                            return IsWindowVisible(hwnd) != FALSE;
#else
                            glfwShowWindow(window_);
                            return IsVisible();
#endif
                        },
                        [this]() {
#if defined(_WIN32)
                            HWND hwnd = glfwGetWin32Window(window_);
                            if (!hwnd) return false;
                            detail::TraceStartupNativeWindowSnapshot(
                                "window.external_cover.arm.before_materialize",
                                hwnd, startup_topmost_lease_state_.lease_active);
                            RECT rect{};
                            const bool read = GetWindowRect(hwnd, &rect) != FALSE;
                            const bool materialized = read &&
                                SetWindowPos(
                                    hwnd,
                                    ShouldBeEffectivelyTopmost()
                                        ? HWND_TOPMOST
                                        : HWND_TOP,
                                    rect.left, rect.top,
                                    rect.right - rect.left,
                                    rect.bottom - rect.top,
                                    SWP_FRAMECHANGED | SWP_NOACTIVATE |
                                        SWP_SHOWWINDOW) != FALSE;
                            detail::TraceStartupNativeWindowSnapshot(
                                "window.external_cover.arm.after_materialize",
                                hwnd, startup_topmost_lease_state_.lease_active);
                            return materialized;
#else
                            return true;
#endif
                        },
                        [this]() { return SetVisible(false); },
                        [this]() { return IsVisible(); },
                        [this]() {
#if defined(_WIN32)
                            const bool flushed = SUCCEEDED(DwmFlush());
                            if (HWND hwnd = glfwGetWin32Window(window_)) {
                                detail::TraceStartupNativeWindowSnapshot(
                                    "window.external_cover.arm.after_flush",
                                    hwnd,
                                    startup_topmost_lease_state_.lease_active);
                            }
                            return flushed;
#else
                            return true;
#endif
                        },
                    };
#if defined(_WIN32)
                if (HWND hwnd = glfwGetWin32Window(window_)) {
                    detail::TraceStartupNativeWindowSnapshot(
                        "window.external_cover.arm.before_show", hwnd,
                        startup_topmost_lease_state_.lease_active);
                }
#endif
                const auto result = detail::ArmExternalCoverReveal(
                    first_present_reveal_external_cover_state_, operations);
                if (!result.succeeded) {
                    if (detail::IsWindowRevealExternalCoverArmRetryable(
                            result)) {
                        LOG_WARN(
                            "External-cover startup Arm rolled back to a "
                            "verified hidden state and remains prepared: {}",
                            detail::WindowRevealExternalCoverErrorName(
                                result.error));
                    } else {
                        LOG_ERROR(
                            "External-cover startup Arm rollback is not "
                            "verified: {}",
                            detail::WindowRevealExternalCoverErrorName(
                                result.error));
                    }
                }
                if (result.succeeded) {
                    return FirstPresentRevealArmResult::Succeeded;
                }
                return detail::IsWindowRevealExternalCoverArmRetryable(result)
                    ? FirstPresentRevealArmResult::RetryableFailure
                    : FirstPresentRevealArmResult::FatalFailure;
            }
#if defined(_WIN32)
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return FirstPresentRevealArmResult::FatalFailure;
            auto operations = MakeFirstPresentRevealCloakOperations(hwnd);
            const auto result = detail::ArmFirstPresentRevealCloak(
                first_present_reveal_cloak_state_, operations);
            if (!result.succeeded) {
                LOG_ERROR("Failed to arm the DWM startup reveal: {}",
                          detail::WindowRevealCloakErrorName(result.error));
            }
            return result.succeeded
                ? FirstPresentRevealArmResult::Succeeded
                : FirstPresentRevealArmResult::FatalFailure;
#else
            return FirstPresentRevealArmResult::Succeeded;
#endif
        }

        bool CancelFirstPresentReveal() {
            if (!window_) return false;
            if (config_.first_present_reveal_mode ==
                FirstPresentRevealMode::ExternalOpaqueCover) {
                auto operations =
                    detail::WindowRevealExternalCoverOperations{
                        [this]() {
#if defined(_WIN32)
                            HWND hwnd = glfwGetWin32Window(window_);
                            if (!hwnd) return false;
                            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                            return IsWindowVisible(hwnd) != FALSE;
#else
                            glfwShowWindow(window_);
                            return IsVisible();
#endif
                        },
                        []() { return true; },
                        [this]() { return SetVisible(false); },
                        [this]() { return IsVisible(); },
                        []() {
#if defined(_WIN32)
                            return SUCCEEDED(DwmFlush());
#else
                            return true;
#endif
                        },
                    };
                const auto result = detail::CancelExternalCoverReveal(
                    first_present_reveal_external_cover_state_, operations);
                if (!result.succeeded) {
                    LOG_ERROR("Failed to cancel external-cover startup "
                              "reveal: {}",
                              detail::WindowRevealExternalCoverErrorName(
                                  result.error));
                }
                return result.succeeded;
            }
#if defined(_WIN32)
            if (!first_present_reveal_cloak_state_.owns_app_cloak &&
                !first_present_reveal_cloak_state_.prepared &&
                !first_present_reveal_cloak_state_.exposure_armed) {
                return true;
            }
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            auto operations = MakeFirstPresentRevealCloakOperations(hwnd);
            const auto ensure =
                detail::EnsureFirstPresentRevealCleanupCloak(
                    first_present_reveal_cloak_state_, operations);
            if (!ensure.succeeded) {
                LOG_ERROR("Failed to establish the DWM cleanup cloak: {}",
                          detail::WindowRevealCloakErrorName(ensure.error));
                return false;
            }
            // Roll back integrations that can force-show/reparent the HWND
            // while our application cloak is still the visibility barrier.
            if (tray_icon_visible_ && !SetTrayIcon({})) return false;
            if (desktop_integration_ ==
                    DesktopIntegrationMode::DesktopBackground &&
                !SetDesktopIntegration(DesktopIntegrationMode::Normal)) {
                return false;
            }
            const auto result = detail::CancelFirstPresentRevealCloak(
                first_present_reveal_cloak_state_, operations);
            if (!result.succeeded) {
                LOG_ERROR("Failed to cancel DWM-cloaked startup reveal: {}",
                          detail::WindowRevealCloakErrorName(result.error));
            }
            return result.succeeded;
#else
            return SetVisible(false);
#endif
        }

        bool IsVisible() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_VISIBLE);
        }

        bool IsMinimized() const {
            return window_ && glfwGetWindowAttrib(window_, GLFW_ICONIFIED);
        }

        std::optional<SessionDisplayState> QuerySessionDisplayState() const {
            return session_display_state_;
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
#if defined(_WIN32)
            if (glfwGetWindowAttrib(
                    window_, GLFW_TRANSPARENT_FRAMEBUFFER) == GLFW_TRUE) {
                HWND hwnd = glfwGetWin32Window(window_);
                const bool applied =
                    detail::ApplyFramebufferTransparencyTransaction(
                        transparent, transparent_enabled_,
                        [hwnd](bool enabled) {
                            return ApplyNativeFramebufferTransparency(
                                hwnd, enabled);
                        });
                native_transparency_policy_valid_ = applied;
                return applied;
            }
#endif
            transparent_enabled_ = transparent;
            return true;
        }
        bool IsTransparent() const {
            return window_ && transparent_enabled_;
        }

#if defined(_WIN32)
        void MaintainDesktopHost() {
            if (!window_ || ShouldClose() || desktop_integration_ !=
                    DesktopIntegrationMode::DesktopBackground) return;
            const ULONGLONG now = GetTickCount64();
            if (now < desktop_next_host_check_tick_) return;
            desktop_next_host_check_tick_ = now + 500;
            const auto warn = [this]() {
                if (!desktop_host_warning_emitted_) {
                    LOG_WARN("Desktop host is temporarily unavailable; "
                             "the event pump will retry attachment");
                    desktop_host_warning_emitted_ = true;
                }
            };
            const HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd || !IsWindow(hwnd)) {
                warn();
                return;
            }
            DesktopHost host = FindDesktopHost(false);
            if (DesktopChildMatchesHost(hwnd, host, desktop_background_extent_)) {
                desktop_host_warning_emitted_ = false;
                return;
            }
            // Reuse an already-live WorkerW for parent/geometry/order repairs.
            // Ask Explorer to materialize a worker only when none is usable;
            // never do shell work each frame or inside a broadcast WndProc.
            if (!host.dedicated_worker) host = FindDesktopHost(true);
            if (!host.window) {
                warn();
                return;
            }
            const HWND previous_parent = GetParent(hwnd);
            const LONG_PTR previous_style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            const LONG_PTR previous_ex_style =
                GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            RECT previous_bounds{};
            RECT host_bounds{};
            if (!GetWindowRect(hwnd, &previous_bounds) ||
                !ResolveDesktopHostBounds(host.window,
                    desktop_background_extent_, &host_bounds)) {
                warn();
                return;
            }
            MapWindowPoints(HWND_DESKTOP, previous_parent,
                            reinterpret_cast<POINT*>(&previous_bounds), 2);
            // IsWindowVisible also includes the parent's visibility. Read our
            // own WS_VISIBLE bit so a hidden old WorkerW is recoverable while
            // an explicit application/tray hide stays hidden after recovery.
            const bool was_visible = (previous_style & WS_VISIBLE) != 0;
            const UINT visibility = was_visible
                ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;
            const auto rollback = [&]() {
                SetParent(hwnd, IsWindow(previous_parent)
                    ? previous_parent : nullptr);
                SetWindowLongPtrW(hwnd, GWL_STYLE, previous_style);
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, previous_ex_style);
                SetWindowPos(hwnd, nullptr,
                             previous_bounds.left, previous_bounds.top,
                             previous_bounds.right - previous_bounds.left,
                             previous_bounds.bottom - previous_bounds.top,
                             SWP_FRAMECHANGED | SWP_NOZORDER |
                                 SWP_NOACTIVATE | visibility);
                warn();
            };
            SetLastError(ERROR_SUCCESS);
            if (!SetWindowLongPtrW(hwnd, GWL_EXSTYLE,
                                  previous_ex_style | WS_EX_NOACTIVATE) &&
                GetLastError() != ERROR_SUCCESS) {
                warn();
                return;
            }
            SetLastError(ERROR_SUCCESS);
            if (!SetParent(hwnd, host.window) &&
                GetLastError() != ERROR_SUCCESS) {
                rollback();
                return;
            }
            SetLastError(ERROR_SUCCESS);
            if (!SetWindowLongPtrW(hwnd, GWL_STYLE,
                    (previous_style & ~(WS_OVERLAPPEDWINDOW | WS_POPUP)) |
                        WS_CHILD) && GetLastError() != ERROR_SUCCESS) {
                rollback();
                return;
            }
            if (!SetWindowPos(hwnd,
                    host.dedicated_worker ? HWND_TOP : HWND_BOTTOM,
                    host_bounds.left, host_bounds.top,
                    host_bounds.right - host_bounds.left,
                    host_bounds.bottom - host_bounds.top,
                    SWP_FRAMECHANGED | SWP_NOACTIVATE | visibility) ||
                !DesktopChildMatchesHost(hwnd, host, desktop_background_extent_) ||
                ((GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0) !=
                    was_visible) {
                rollback();
                return;
            }
            // Recovery deliberately leaves desktop_previous_* and windowed_*
            // untouched: leaving desktop mode must restore the user's original
            // normal window, not a stale full-screen shell-child snapshot.
            RedrawWindow(host.window, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ALLCHILDREN);
            desktop_host_warning_emitted_ = false;
            LOG_INFO("Desktop background host attachment recovered");
        }
#endif

        bool SetDesktopIntegration(DesktopIntegrationMode mode) {
#if defined(_WIN32)
            if (!window_) return false;
            if (mode == desktop_integration_) return true;
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return false;
            if (mode == DesktopIntegrationMode::DesktopBackground) {
                const DesktopHost desktop_host = FindDesktopHost(true);
                const HWND host = desktop_host.window;
                if (!host) return false;
                RECT bounds{};
                if (!ResolveDesktopHostBounds(host, desktop_background_extent_,
                                              &bounds)) return false;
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
                const auto previous_startup_lease =
                    startup_topmost_lease_state_;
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
                                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    if (previous_startup_lease.lease_active) {
                        startup_topmost_lease_state_ = previous_startup_lease;
                        auto operations =
                            MakeStartupTopmostLeaseOperations(hwnd);
                        // Restoring WS_EX_TOPMOST alone does not restore the
                        // native topmost z-order band. Re-promote and flush
                        // the original lease after restoring top-level form.
                        if (!operations.set_effective_topmost(true) ||
                            !operations.flush_compositor() ||
                            !detail::ReadStartupEffectiveTopmost(
                                startup_topmost_lease_state_, operations,
                                true)) {
                            LOG_ERROR("Failed to restore startup topmost "
                                      "lease after desktop attachment failed");
                        }
                    }
                };
                // Reparenting an ordinary top-level HWND can activate it even
                // when the subsequent SetWindowPos is no-activate. Keep the
                // entire desktop-host transaction passive; leaving desktop
                // mode restores the exact prior extended style.
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR old_ex_style = SetWindowLongPtrW(
                    hwnd, GWL_EXSTYLE,
                    previous_ex_style | WS_EX_NOACTIVATE);
                if (old_ex_style == 0 &&
                    GetLastError() != ERROR_SUCCESS) return false;
                if (startup_topmost_lease_state_.lease_active) {
                    auto operations = MakeStartupTopmostLeaseOperations(hwnd);
                    // HWND_NOTOPMOST is a top-level z-order transaction.
                    // Releasing after SetParent leaves a WS_CHILD window that
                    // cannot reliably clear/verify the startup lease bit.
                    if (!detail::MaintainStartupTopmostLease(
                            startup_topmost_lease_state_,
                            detail::StartupTopmostLeaseLifecycle::
                                DesktopTransition,
                            operations)) {
                        rollback();
                        return false;
                    }
                }
                SetLastError(ERROR_SUCCESS);
                const HWND previous = SetParent(hwnd, host);
                if (!previous && GetLastError() != ERROR_SUCCESS) {
                    rollback();
                    return false;
                }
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
                const HWND insert_after = desktop_host.dedicated_worker
                    ? HWND_TOP : HWND_BOTTOM;
                if (!SetWindowPos(hwnd, insert_after, bounds.left, bounds.top,
                                  bounds.right - bounds.left,
                                  bounds.bottom - bounds.top,
                                  SWP_FRAMECHANGED | SWP_NOACTIVATE |
                                      SWP_SHOWWINDOW)) {
                    rollback();
                    return false;
                }
                ShowWindow(hwnd, SW_SHOWNA);
                RedrawWindow(host, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
                desktop_previous_parent_ = previous_parent;
                desktop_previous_style_ = previous_style;
                // The native TOPMOST bit may have belonged only to the
                // startup continuity lease that the desktop transition just
                // released. Never persist that temporary ownership into the
                // normal-window restoration snapshot.
                desktop_previous_ex_style_ =
                    startup_topmost_lease_state_.logical_always_on_top
                        ? previous_ex_style
                        : previous_ex_style &
                              ~static_cast<LONG_PTR>(WS_EX_TOPMOST);
                LOG_INFO("Window attached to desktop {} host",
                         desktop_host.dedicated_worker
                             ? "WorkerW" : "icon/Progman fallback");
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
                const LONG_PTR restored_ex_style =
                    !startup_topmost_lease_state_.logical_always_on_top &&
                            !startup_topmost_lease_state_.lease_active
                        ? desktop_previous_ex_style_ &
                              ~static_cast<LONG_PTR>(WS_EX_TOPMOST)
                        : desktop_previous_ex_style_;
                const LONG_PTR old_ex_style = SetWindowLongPtrW(
                    hwnd, GWL_EXSTYLE, restored_ex_style);
                if (old_ex_style == 0 && GetLastError() != ERROR_SUCCESS) {
                    restore_desktop_child();
                    return false;
                }
                if (!SetWindowPos(hwnd, nullptr, windowed_x_, windowed_y_,
                                  std::max(windowed_width_, 1),
                                  std::max(windowed_height_, 1),
                                  SWP_FRAMECHANGED | SWP_NOZORDER |
                                      SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
                    restore_desktop_child();
                    return false;
                }
                if (!startup_topmost_lease_state_.logical_always_on_top &&
                    !startup_topmost_lease_state_.lease_active) {
                    auto lease_operations =
                        MakeStartupTopmostLeaseOperations(hwnd);
                    // SetWindowLongPtr can clear the style readback without
                    // moving the HWND out of the topmost z-order band. Always
                    // execute and flush the native demotion transaction here,
                    // then verify the resulting style instead of accepting an
                    // early matching read.
                    if (!lease_operations.set_effective_topmost ||
                        !lease_operations.set_effective_topmost(false) ||
                        !lease_operations.flush_compositor ||
                        !lease_operations.flush_compositor() ||
                        !detail::ReadStartupEffectiveTopmost(
                            startup_topmost_lease_state_, lease_operations,
                            false)) {
                        restore_desktop_child();
                        return false;
                    }
                }
                desktop_previous_parent_ = nullptr;
                desktop_previous_style_ = 0;
                desktop_previous_ex_style_ = 0;
                LOG_INFO("Window detached from desktop WorkerW host");
            }
            desktop_integration_ = mode;
            desktop_next_host_check_tick_ = 0;
            desktop_host_warning_emitted_ = false;
            return true;
#else
            (void)mode;
            return false;
#endif
        }

        DesktopIntegrationMode GetDesktopIntegration() const {
            return desktop_integration_;
        }

        bool SetDesktopBackgroundExtent(DesktopBackgroundExtent extent) {
#if defined(_WIN32)
            if (!window_ ||
                (extent != DesktopBackgroundExtent::VirtualDesktop &&
                 extent != DesktopBackgroundExtent::PrimaryDisplay)) return false;
            if (extent == desktop_background_extent_) return true;
            if (desktop_integration_ != DesktopIntegrationMode::Normal) return false;
            desktop_background_extent_ = extent;
            return true;
#else
            (void)extent;
            return false;
#endif
        }

        DesktopBackgroundExtent GetDesktopBackgroundExtent() const {
            return desktop_background_extent_;
        }

        bool SetTrayIcon(const TrayIconConfig& config) {
#if defined(_WIN32)
            if (!window_) return false;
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
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.uID = 1;
            if (!config.visible) {
                data.hWnd = tray_owner_window_;
                const bool result = !tray_icon_visible_ ||
                    (tray_owner_window_ &&
                     Shell_NotifyIconW(NIM_DELETE, &data) != FALSE);
                tray_icon_visible_ = false;
                DestroyTrayOwnerWindow();
                return result;
            }
            if (!EnsureTrayOwnerWindow()) {
                return false;
            }
            if (!EnsureWindowSubclass()) {
                if (!tray_icon_visible_) DestroyTrayOwnerWindow();
                return false;
            }
            if (taskbar_created_message_ == 0) {
                taskbar_created_message_ = RegisterWindowMessageW(
                    L"TaskbarCreated");
            }
            data.hWnd = tray_owner_window_;
            data.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
            data.uCallbackMessage = kTrayCallbackMessage;
            HICON extracted_large_icon = nullptr;
            HICON extracted_small_icon = nullptr;
            std::wstring executable_path(32768, L'\0');
            const DWORD executable_path_length = GetModuleFileNameW(
                nullptr, executable_path.data(),
                static_cast<DWORD>(executable_path.size()));
            bool owns_extracted_icon = false;
            if (executable_path_length > 0 &&
                executable_path_length <
                    static_cast<DWORD>(executable_path.size())) {
                executable_path.resize(executable_path_length);
                owns_extracted_icon = ExtractIconExW(
                    executable_path.c_str(), 0, &extracted_large_icon,
                    &extracted_small_icon, 1) > 0;
            }
            data.hIcon = extracted_small_icon
                ? extracted_small_icon
                : extracted_large_icon
                    ? extracted_large_icon
                    : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
            const std::wstring tooltip = Utf8ToWide(config.tooltip);
            wcsncpy_s(data.szTip, tooltip.empty() ? L"Leisure Engine" :
                      tooltip.c_str(), _TRUNCATE);
            const DWORD action = tray_icon_visible_ ? NIM_MODIFY : NIM_ADD;
            bool notified = Shell_NotifyIconW(action, &data) != FALSE;
            // Duplicate TaskbarCreated broadcasts can arrive while our icon
            // already exists. Re-publication must be idempotent and retain
            // the independent callback owner in that case.
            if (!notified && action == NIM_ADD) {
                notified = Shell_NotifyIconW(NIM_MODIFY, &data) != FALSE;
            }
            // A shell icon can disappear without a delivered TaskbarCreated
            // broadcast. Re-publish only this application's own icon when a
            // normal refresh finds it missing.
            if (!notified && action == NIM_MODIFY) {
                notified = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
            }
            if (owns_extracted_icon) {
                if (extracted_small_icon) {
                    DestroyIcon(extracted_small_icon);
                }
                if (extracted_large_icon &&
                    extracted_large_icon != extracted_small_icon) {
                    DestroyIcon(extracted_large_icon);
                }
            }
            if (!notified) {
                if (!tray_icon_visible_) DestroyTrayOwnerWindow();
                return false;
            }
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
        static constexpr wchar_t kTrayOwnerClassName[] =
            L"LeisureEngineTrayMenuOwnerWindowV1";

        static HWND RootOwnerOrSelf(HWND hwnd) {
            if (!hwnd) return nullptr;
            HWND root = GetAncestor(hwnd, GA_ROOTOWNER);
            return root ? root : hwnd;
        }

        static bool EnsureTrayOwnerClassRegistered() {
            static const bool registered = []() {
                WNDCLASSEXW window_class{};
                window_class.cbSize = sizeof(window_class);
                window_class.lpfnWndProc = &TrayOwnerWindowProc;
                window_class.hInstance = GetModuleHandleW(nullptr);
                window_class.lpszClassName = kTrayOwnerClassName;
                SetLastError(ERROR_SUCCESS);
                const ATOM atom = RegisterClassExW(&window_class);
                return atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
            }();
            return registered;
        }

        bool EnsureTrayOwnerWindow() {
            if (tray_owner_window_ && IsWindow(tray_owner_window_)) {
                return true;
            }
            tray_owner_window_ = nullptr;
            if (!EnsureTrayOwnerClassRegistered()) {
                LOG_ERROR("Failed to register the Windows tray owner class");
                return false;
            }
            tray_owner_window_ = CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kTrayOwnerClassName,
                L"Leisure Engine tray menu owner", WS_POPUP, -32000, -32000,
                1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), this);
            if (!tray_owner_window_) {
                LOG_ERROR("Failed to create the hidden Windows tray owner");
                return false;
            }
            const LONG_PTR ex_style =
                GetWindowLongPtrW(tray_owner_window_, GWL_EXSTYLE);
            HWND render_window = window_ ? glfwGetWin32Window(window_) : nullptr;
            const bool valid =
                IsWindowVisible(tray_owner_window_) == FALSE &&
                (ex_style & WS_EX_TOOLWINDOW) != 0 &&
                (ex_style & WS_EX_NOACTIVATE) != 0 &&
                RootOwnerOrSelf(tray_owner_window_) == tray_owner_window_ &&
                tray_owner_window_ != render_window;
            if (!valid) {
                LOG_ERROR("Windows tray owner did not remain an independent "
                          "hidden no-activate tool window");
                DestroyTrayOwnerWindow();
                return false;
            }
            return true;
        }

        void DestroyTrayOwnerWindow() {
            if (!tray_owner_window_) return;
            HWND owner = tray_owner_window_;
            tray_owner_window_ = nullptr;
            if (IsWindow(owner)) DestroyWindow(owner);
        }

        NOTIFYICONDATAW MakeTrayIconIdentity() const {
            NOTIFYICONDATAW data{};
            data.cbSize = sizeof(data);
            data.hWnd = tray_owner_window_;
            data.uID = 1;
            return data;
        }

        void RestoreForegroundAfterTrayMenu(HWND previous_foreground) {
            // Shell recommends NIM_SETFOCUS after a notification-area menu.
            // Do it before restoring the user's prior foreground window so the
            // final observable foreground root remains unchanged.
            NOTIFYICONDATAW data = MakeTrayIconIdentity();
            if (data.hWnd) {
                (void)Shell_NotifyIconW(NIM_SETFOCUS, &data);
            }
            if (previous_foreground &&
                previous_foreground != tray_owner_window_ &&
                IsWindow(previous_foreground) &&
                GetForegroundWindow() != previous_foreground &&
                (!SetForegroundWindow(previous_foreground) ||
                 RootOwnerOrSelf(GetForegroundWindow()) !=
                     RootOwnerOrSelf(previous_foreground))) {
                LOG_WARN("Windows tray menu could not restore the prior "
                         "foreground window");
            }
        }

        void DispatchTrayCommand(uint32_t command) {
            if (!command) return;
            const bool data_driven = !config_.tray_icon.menu_items.empty();
            if (data_driven) {
                const auto callback = config_.tray_icon.command_callback;
                if (callback) callback(command);
            } else if (command == 1) {
                SetVisible(!IsVisible());
            } else if (command == 2) {
                SetDesktopIntegration(
                    desktop_integration_ ==
                            DesktopIntegrationMode::DesktopBackground
                        ? DesktopIntegrationMode::Normal
                        : DesktopIntegrationMode::DesktopBackground);
            } else if (command == 3 && window_) {
                glfwSetWindowShouldClose(window_, GLFW_TRUE);
            }
        }

        std::optional<uint32_t> ResolveInjectedTrayMenuCommand() const {
            char value[32]{};
            const DWORD length = GetEnvironmentVariableA(
                "LEISURE_TEST_WINDOWS_TRAY_MENU_COMMAND_ID", value,
                static_cast<DWORD>(sizeof(value)));
            if (length == 0 || length >= sizeof(value)) {
                return std::nullopt;
            }
            char* end = nullptr;
            const unsigned long parsed = std::strtoul(value, &end, 10);
            if (!end || *end != '\0' || parsed == 0 ||
                parsed > std::numeric_limits<uint32_t>::max()) {
                return std::nullopt;
            }
            const uint32_t command = static_cast<uint32_t>(parsed);
            if (!config_.tray_icon.menu_items.empty()) {
                const auto match = std::find_if(
                    config_.tray_icon.menu_items.begin(),
                    config_.tray_icon.menu_items.end(),
                    [command](const TrayMenuItem& item) {
                        return item.type == TrayMenuItemType::Command &&
                               item.enabled && item.id == command;
                    });
                return match != config_.tray_icon.menu_items.end()
                    ? std::optional<uint32_t>(command)
                    : std::nullopt;
            }
            return command <= 3 ? std::optional<uint32_t>(command)
                                : std::nullopt;
        }

        void ShowTrayContextMenu(HWND owner) {
            HMENU menu = CreatePopupMenu();
            if (!menu) return;
            const bool data_driven = !config_.tray_icon.menu_items.empty();
            bool menu_built = true;
            if (data_driven) {
                for (const TrayMenuItem& item : config_.tray_icon.menu_items) {
                    if (item.type == TrayMenuItemType::Separator) {
                        menu_built =
                            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) != FALSE &&
                            menu_built;
                        continue;
                    }
                    UINT flags = MF_STRING;
                    if (!item.enabled) flags |= MF_GRAYED;
                    if (item.checked) flags |= MF_CHECKED;
                    const std::wstring label = Utf8ToWide(item.label);
                    menu_built = AppendMenuW(
                                     menu, flags, item.id, label.c_str()) != FALSE &&
                                 menu_built;
                }
            } else {
                const std::wstring show =
                    Utf8ToWide(config_.tray_icon.show_label);
                const std::wstring hide =
                    Utf8ToWide(config_.tray_icon.hide_label);
                const std::wstring use_desktop = Utf8ToWide(
                    config_.tray_icon.use_desktop_background_label);
                const std::wstring leave_desktop = Utf8ToWide(
                    config_.tray_icon.leave_desktop_background_label);
                const std::wstring exit =
                    Utf8ToWide(config_.tray_icon.exit_label);
                menu_built =
                    AppendMenuW(menu, MF_STRING, 1,
                                IsVisible() ? hide.c_str() : show.c_str()) !=
                        FALSE &&
                    AppendMenuW(
                        menu, MF_STRING, 2,
                        desktop_integration_ ==
                                DesktopIntegrationMode::DesktopBackground
                            ? leave_desktop.c_str()
                            : use_desktop.c_str()) != FALSE &&
                    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) != FALSE &&
                    AppendMenuW(menu, MF_STRING, 3, exit.c_str()) != FALSE;
            }
            if (!menu_built) {
                DestroyMenu(menu);
                LOG_WARN("Windows tray context menu could not be built");
                return;
            }

            POINT point{};
            GetCursorPos(&point);
            UINT command = 0;
            HWND previous_foreground = nullptr;
            bool used_native_menu = false;
            if (const auto injected = ResolveInjectedTrayMenuCommand()) {
                // A real TrackPopupMenu requires interactive foreground input.
                // Focused native gates may inject only the returned command;
                // they still enter through this owner's WM_RBUTTONUP branch,
                // build the production menu, and use the production callback.
                command = *injected;
            } else {
                used_native_menu = true;
                previous_foreground = GetForegroundWindow();
                if (SetForegroundWindow(owner) &&
                    GetForegroundWindow() == owner) {
                    command = TrackPopupMenu(
                        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x,
                        point.y, 0, owner, nullptr);
                } else {
                    LOG_WARN(
                        "Hidden tray owner could not acquire foreground for "
                        "the notification-area context menu");
                }
            }
            DestroyMenu(menu);
            if (used_native_menu) {
                PostMessageW(owner, WM_NULL, 0, 0);
                RestoreForegroundAfterTrayMenu(previous_foreground);
            }
            DispatchTrayCommand(command);
        }

        static LRESULT CALLBACK TrayOwnerWindowProc(
            HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
            if (message == WM_NCCREATE) {
                const auto* create =
                    reinterpret_cast<const CREATESTRUCTW*>(lparam);
                SetWindowLongPtrW(
                    hwnd, GWLP_USERDATA,
                    reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            }
            auto* self = reinterpret_cast<Impl*>(
                GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            if (!self) return DefWindowProcW(hwnd, message, wparam, lparam);

            if (self->taskbar_created_message_ != 0 &&
                message == self->taskbar_created_message_) {
                self->shell_restart_pending_ = true;
                self->shell_next_retry_tick_ = 0;
                self->desktop_next_host_check_tick_ = 0;
                return 0;
            }
            if (message == WM_SETTINGCHANGE || message == WM_DISPLAYCHANGE) {
                self->desktop_next_host_check_tick_ = 0;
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
                        if (HWND render_window =
                                glfwGetWin32Window(self->window_)) {
                            SetForegroundWindow(render_window);
                        }
                    }
                }
                return 0;
            }
            if (message == kTrayCallbackMessage &&
                static_cast<UINT>(lparam) == WM_RBUTTONUP) {
                self->ShowTrayContextMenu(hwnd);
                return 0;
            }
            if (message == WM_NCDESTROY) {
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return DefWindowProcW(hwnd, message, wparam, lparam);
        }

        void RegisterSessionDisplayNotification() {
            if (session_display_notification_) return;
            session_display_state_.reset();
            DWORD session_id = 0;
            if (!window_ || !ProcessIdToSessionId(GetCurrentProcessId(), &session_id) ||
                session_id == 0) return;
            HWND hwnd = glfwGetWin32Window(window_);
            if (!hwnd) return;
            // Registration can deliver the initial notification synchronously.
            accept_session_display_notifications_ = true;
            session_display_notification_ = RegisterPowerSettingNotification(
                hwnd, &kSessionDisplayStatusGuid, DEVICE_NOTIFY_WINDOW_HANDLE);
            if (!session_display_notification_) {
                accept_session_display_notifications_ = false;
                session_display_state_.reset();
                LOG_WARN("Session display notifications unavailable: {}", GetLastError());
            }
        }

        void UnregisterSessionDisplayNotification() {
            accept_session_display_notifications_ = false;
            if (session_display_notification_) {
                const HPOWERNOTIFY handle = session_display_notification_;
                session_display_notification_ = nullptr;
                UnregisterPowerSettingNotification(handle);
            }
            session_display_state_.reset();
        }

        bool HandleSessionDisplayNotification(const POWERBROADCAST_SETTING* setting) {
            if (!accept_session_display_notifications_ || !setting ||
                !IsEqualGUID(setting->PowerSetting, kSessionDisplayStatusGuid)) return false;
            // A malformed/unknown status is unknown, never a fabricated Off.
            session_display_state_ = detail::DecodeSessionDisplayNotification(
                setting->Data, setting->DataLength);
            return true;
        }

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
            if (message == WM_POWERBROADCAST && wparam == PBT_POWERSETTINGCHANGE &&
                self->HandleSessionDisplayNotification(
                    reinterpret_cast<const POWERBROADCAST_SETTING*>(lparam))) {
                return TRUE;
            }
            if (message == WM_NCDESTROY) {
                self->UnregisterSessionDisplayNotification();
            }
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
                self->shell_restart_pending_ = true;
                self->shell_next_retry_tick_ = 0;
                self->desktop_next_host_check_tick_ = 0;
                return 0;
            }
            if (message == WM_SETTINGCHANGE || message == WM_DISPLAYCHANGE) {
                self->desktop_next_host_check_tick_ = 0;
            }
            const LRESULT result = CallWindowProcW(
                self->original_window_proc_, hwnd, message, wparam, lparam);
            if ((message == WM_DWMCOMPOSITIONCHANGED ||
                 message == WM_DWMCOLORIZATIONCOLORCHANGED) &&
                glfwGetWindowAttrib(
                    self->window_, GLFW_TRANSPARENT_FRAMEBUFFER) ==
                    GLFW_TRUE) {
                self->native_transparency_policy_valid_ =
                    detail::ReassertFramebufferTransparencyPolicy(
                        self->transparent_enabled_,
                        [hwnd](bool enabled) {
                            return ApplyNativeFramebufferTransparency(
                                hwnd, enabled);
                        });
                if (!self->native_transparency_policy_valid_) {
                    LOG_ERROR("Failed to reapply the Windows framebuffer "
                              "transparency policy after a DWM change");
                    glfwSetWindowShouldClose(self->window_, GLFW_TRUE);
                }
            }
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

        std::optional<std::string> GetClipboardText() const {
            if (!window_) return std::nullopt;
            const char* text = glfwGetClipboardString(window_);
            return text ? std::optional<std::string>(text) : std::nullopt;
        }

        bool SetClipboardText(std::string_view text) {
            if (!window_ || text.find('\0') != std::string_view::npos)
                return false;
            const std::string terminated(text);
            // GLFW reports clipboard write failures through its error state.
            // Discard an older error so it cannot misreport this operation.
            (void)glfwGetError(nullptr);
            glfwSetClipboardString(window_, terminated.c_str());
            return glfwGetError(nullptr) == GLFW_NO_ERROR;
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
#if defined(_WIN32)
        static std::optional<bool> ReadNativeTopmost(HWND hwnd) {
            if (!hwnd) return std::nullopt;
            SetLastError(ERROR_SUCCESS);
            const LONG_PTR ex_style =
                GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (ex_style == 0 && GetLastError() != ERROR_SUCCESS) {
                return std::nullopt;
            }
            return (ex_style & static_cast<LONG_PTR>(WS_EX_TOPMOST)) != 0;
        }

        static bool IsOwnedForeground(HWND hwnd) {
            if (!hwnd) return false;
            HWND foreground = GetForegroundWindow();
            if (!foreground) return false;
            HWND main_root_owner = GetAncestor(hwnd, GA_ROOTOWNER);
            HWND foreground_root_owner =
                GetAncestor(foreground, GA_ROOTOWNER);
            if (!main_root_owner) main_root_owner = hwnd;
            if (!foreground_root_owner) foreground_root_owner = foreground;
            return main_root_owner == foreground_root_owner;
        }

        detail::StartupTopmostLeaseOperations
        MakeStartupTopmostLeaseOperations(HWND hwnd) {
            return detail::StartupTopmostLeaseOperations{
                [hwnd](bool enabled) {
                    return SetWindowPos(
                               hwnd,
                               enabled ? HWND_TOPMOST : HWND_NOTOPMOST,
                               0, 0, 0, 0,
                               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                                   SWP_NOOWNERZORDER) != FALSE;
                },
                [hwnd]() { return ReadNativeTopmost(hwnd); },
                []() { return SUCCEEDED(DwmFlush()); },
                [hwnd]() { return IsOwnedForeground(hwnd); },
                [hwnd]() {
                    // This is the lease's sole activation attempt. The event
                    // pump only observes foreground ownership and maintains
                    // z-order; it never calls SetForegroundWindow again.
                    if (SetForegroundWindow(hwnd) != FALSE &&
                        GetForegroundWindow() == hwnd) {
                        (void)SetFocus(hwnd);
                    }
                },
            };
        }

        std::optional<uint32_t> ReadNativeCloakReasons(HWND hwnd) const {
            DWORD reasons = 0;
            if (!hwnd || FAILED(DwmGetWindowAttribute(
                             hwnd, DWMWA_CLOAKED, &reasons,
                             sizeof(reasons)))) {
                return std::nullopt;
            }
            return static_cast<uint32_t>(reasons);
        }

#endif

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
            // Preserve the legacy hide-to-tray policy unless the application
            // explicitly wants its normal close/save callback with a tray.
            if (self->tray_icon_visible_ &&
                self->config_.tray_icon.hide_window_on_close) {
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
        std::optional<SessionDisplayState> session_display_state_;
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
        DesktopBackgroundExtent desktop_background_extent_ =
            DesktopBackgroundExtent::VirtualDesktop;
        bool transparent_enabled_ = config_.transparent;
#if defined(_WIN32)
        bool native_transparency_policy_valid_ = true;
#endif
        detail::StartupTopmostLeaseState startup_topmost_lease_state_{};
        bool startup_topmost_lease_maintenance_warning_emitted_ = false;
        detail::WindowRevealExternalCoverState
            first_present_reveal_external_cover_state_{};
#if defined(_WIN32)
        detail::WindowRevealCloakState first_present_reveal_cloak_state_{};
        HWND desktop_previous_parent_ = nullptr;
        LONG_PTR desktop_previous_style_ = 0;
        LONG_PTR desktop_previous_ex_style_ = 0;
        ULONGLONG desktop_next_host_check_tick_ = 0;
        bool desktop_host_warning_emitted_ = false;
        bool shell_restart_pending_ = false;
        ULONGLONG shell_next_retry_tick_ = 0;
        bool tray_icon_visible_ = false;
        HWND tray_owner_window_ = nullptr;
        WNDPROC original_window_proc_ = nullptr;
        HPOWERNOTIFY session_display_notification_ = nullptr;
        bool accept_session_display_notifications_ = false;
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
    bool GLFWWindow::PrepareFirstPresentReveal() {
        return impl_->PrepareFirstPresentReveal();
    }
    FirstPresentRevealArmResult GLFWWindow::ArmFirstPresentReveal() {
        return impl_->ArmFirstPresentReveal();
    }
    bool GLFWWindow::RevealAfterFirstPresent() {
        return impl_->RevealAfterFirstPresent();
    }
    bool GLFWWindow::AdoptStartupTopmostLease() {
        return impl_->AdoptStartupTopmostLease();
    }
    bool GLFWWindow::HasStartupTopmostLease() const {
        return impl_->HasStartupTopmostLease();
    }
    bool GLFWWindow::CancelFirstPresentReveal() {
        return impl_->CancelFirstPresentReveal();
    }
    bool GLFWWindow::IsVisible() const { return impl_->IsVisible(); }
    bool GLFWWindow::IsMinimized() const { return impl_->IsMinimized(); }
    std::optional<SessionDisplayState> GLFWWindow::QuerySessionDisplayState() const {
        return impl_->QuerySessionDisplayState();
    }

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
    bool GLFWWindow::SetDesktopBackgroundExtent(DesktopBackgroundExtent extent) {
        return impl_->SetDesktopBackgroundExtent(extent);
    }
    DesktopBackgroundExtent GLFWWindow::GetDesktopBackgroundExtent() const {
        return impl_->GetDesktopBackgroundExtent();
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

    std::optional<std::string> GLFWWindow::GetClipboardText() const {
        return impl_->GetClipboardText();
    }

    bool GLFWWindow::SetClipboardText(std::string_view text) {
        return impl_->SetClipboardText(text);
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
