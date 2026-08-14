#pragma once

#include <cstdio>
#include <cstdlib>

namespace leisure::detail {

// Use only for violated engine invariants and unrecoverable process-wide
// failures. Recoverable input, I/O, and backend failures must use result types.
[[noreturn]] inline void FailFast(const char* message) noexcept {
  if (message && *message) {
    std::fputs("Leisure fatal error: ", stderr);
    std::fputs(message, stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
  }
  std::abort();
}

}  // namespace leisure::detail
