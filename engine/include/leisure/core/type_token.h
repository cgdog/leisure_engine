#pragma once

namespace leisure {

/** Lightweight process-local runtime type identity without C++ RTTI. */
using TypeToken = const void *;

/**
 * Returns one stable token for a type within a caller-defined identity domain.
 *
 * Domain prevents unrelated registries from accidentally sharing identities.
 */
template <typename Domain, typename T>
TypeToken GetTypeToken() noexcept {
  static const char token = 0;
  return &token;
}

} // namespace leisure
