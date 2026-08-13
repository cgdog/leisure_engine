#pragma once

#include <cstdint>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

namespace leisure::detail {

namespace startup_trace_detail {

struct State {
  std::mutex mutex;
  std::ofstream stream;
};

inline State& GetState() {
  static State state;
  return state;
}

inline std::int64_t ReadCounter() {
#if defined(_WIN32)
  LARGE_INTEGER value{};
  return QueryPerformanceCounter(&value) ? value.QuadPart : 0;
#else
  using Clock = std::chrono::steady_clock;
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             Clock::now().time_since_epoch())
      .count();
#endif
}

inline std::int64_t ReadFrequency() {
#if defined(_WIN32)
  LARGE_INTEGER value{};
  return QueryPerformanceFrequency(&value) ? value.QuadPart : 0;
#else
  return 1'000'000'000;
#endif
}

}  // namespace startup_trace_detail

// Private, opt-in startup evidence channel. Every write is flushed so a
// helper can retain the last native transition even if startup terminates.
inline bool ConfigureStartupTrace(const std::filesystem::path& path) {
  auto& state = startup_trace_detail::GetState();
  std::scoped_lock lock(state.mutex);
  state.stream.close();
  state.stream.clear();
  if (path.empty()) return true;
  std::error_code error;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
  }
  state.stream.open(path, std::ios::out | std::ios::trunc);
  if (!state.stream) return false;
  state.stream << "qpc,qpc_frequency,event,details\n";
  state.stream.flush();
  return state.stream.good();
}

inline bool IsStartupTraceEnabled() {
  auto& state = startup_trace_detail::GetState();
  std::scoped_lock lock(state.mutex);
  return state.stream.is_open();
}

inline void WriteStartupTrace(std::string_view event,
                              std::string_view details = {}) {
  auto& state = startup_trace_detail::GetState();
  std::scoped_lock lock(state.mutex);
  if (!state.stream.is_open()) return;
  state.stream << startup_trace_detail::ReadCounter() << ','
               << startup_trace_detail::ReadFrequency() << ',' << event << ','
               << details << '\n';
  state.stream.flush();
}

inline void ResetStartupTraceForTesting() {
  auto& state = startup_trace_detail::GetState();
  std::scoped_lock lock(state.mutex);
  state.stream.close();
  state.stream.clear();
}

#if defined(_WIN32)
inline void TraceStartupNativeWindowSnapshot(std::string_view event,
                                             HWND window,
                                             bool startup_lease_active) {
  if (!IsStartupTraceEnabled()) return;
  RECT window_rect{};
  RECT client_rect{};
  POINT client_top_left{};
  POINT client_bottom_right{};
  const bool has_window_rect =
      window && GetWindowRect(window, &window_rect) != FALSE;
  const bool has_client_rect =
      window && GetClientRect(window, &client_rect) != FALSE;
  bool has_client_screen_rect = false;
  if (has_client_rect) {
    client_top_left = {client_rect.left, client_rect.top};
    client_bottom_right = {client_rect.right, client_rect.bottom};
    has_client_screen_rect =
        ClientToScreen(window, &client_top_left) != FALSE &&
        ClientToScreen(window, &client_bottom_right) != FALSE;
  }
  DWORD cloak_reasons = 0;
  const bool has_cloak = window &&
      SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak_reasons,
                                      sizeof(cloak_reasons)));
  const LONG_PTR style = window ? GetWindowLongPtrW(window, GWL_STYLE) : 0;
  const LONG_PTR ex_style =
      window ? GetWindowLongPtrW(window, GWL_EXSTYLE) : 0;
  HWND root_at_center = nullptr;
  if (has_client_screen_rect) {
    const POINT center{
        client_top_left.x +
            (client_bottom_right.x - client_top_left.x) / 2,
        client_top_left.y +
            (client_bottom_right.y - client_top_left.y) / 2};
    root_at_center = GetAncestor(WindowFromPoint(center), GA_ROOT);
  }

  std::ostringstream details;
  details << "hwnd=" << reinterpret_cast<std::uintptr_t>(window)
          << ";visible="
          << (window && IsWindowVisible(window) != FALSE)
          << ";iconic=" << (window && IsIconic(window) != FALSE)
          << ";cloak_valid=" << has_cloak
          << ";cloaked=" << (has_cloak && cloak_reasons != 0)
          << ";cloak_reasons=" << cloak_reasons << ";style="
          << static_cast<std::uintptr_t>(style) << ";exstyle="
          << static_cast<std::uintptr_t>(ex_style) << ";window_rect_valid="
          << has_window_rect << ";window_rect=" << window_rect.left << ':'
          << window_rect.top << ':' << window_rect.right << ':'
          << window_rect.bottom << ";client_rect_valid="
          << has_client_screen_rect << ";client_rect=" << client_top_left.x
          << ':' << client_top_left.y << ':' << client_bottom_right.x << ':'
          << client_bottom_right.y << ";topmost="
          << ((ex_style & WS_EX_TOPMOST) != 0) << ";root_center="
          << reinterpret_cast<std::uintptr_t>(root_at_center)
          << ";lease=" << startup_lease_active;
  WriteStartupTrace(event, details.str());
}
#endif

}  // namespace leisure::detail
