#pragma once

#include <leisure/core/window.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

namespace leisure::detail {

inline std::optional<SessionDisplayState> DecodeSessionDisplayNotification(
    const void* data, std::size_t size) {
  if (!data || size != sizeof(std::uint32_t)) return std::nullopt;
  std::uint32_t value = 0;
  std::memcpy(&value, data, sizeof(value));
  switch (value) {
    case 0: return SessionDisplayState::Off;
    case 1: return SessionDisplayState::On;
    case 2: return SessionDisplayState::Dimmed;
    default: return std::nullopt;
  }
}

constexpr bool ShouldSuspendForSessionDisplay(
    bool enabled, std::optional<SessionDisplayState> state) {
  return enabled && state == SessionDisplayState::Off;
}

}  // namespace leisure::detail
