#pragma once

#include <type_traits>

#include "leisure/core/type_token.h"

namespace leisure {

/** Graphics backend that owns an RHI object. */
enum class RHIBackend {
  Vulkan,
  Metal,
  D3D12,
  /** The WebGPU graphics API exposed by the browser. */
  WebGPU,
};

/**
 * Base contract shared by backend-owned RHI objects.
 *
 * Runtime backend identity replaces C++ RTTI at RHI abstraction boundaries.
 */
class IRHIObject {
public:
  virtual ~IRHIObject() = default;

  /** Returns the backend that created and exclusively owns this object. */
  virtual RHIBackend GetBackend() const noexcept = 0;

  /**
   * Returns the concrete implementation identity used for checked casts.
   *
   * Test doubles and application-defined objects may keep the null default;
   * they will never be mistaken for a built-in backend implementation.
   */
  virtual TypeToken GetImplementationType() const noexcept { return nullptr; }

protected:
  IRHIObject() = default;
};

struct RHIImplementationTypeDomain;

/** Returns the process-local identity for one concrete RHI implementation. */
template <typename Implementation>
TypeToken GetRHIImplementationType() noexcept {
  return GetTypeToken<RHIImplementationTypeDomain, Implementation>();
}

/** Implements immutable backend and concrete-type identity. */
template <RHIBackend Backend, typename Implementation, typename Interface>
class RHIBackendObject : public Interface {
public:
  RHIBackend GetBackend() const noexcept final { return Backend; }
  TypeToken GetImplementationType() const noexcept final {
    return GetRHIImplementationType<Implementation>();
  }

protected:
  RHIBackendObject() = default;
};

/**
 * Validates backend ownership before converting an RHI interface pointer.
 *
 * A backend or concrete implementation mismatch returns nullptr instead of
 * invoking undefined behavior or relying on C++ RTTI.
 */
template <typename Target, RHIBackend Backend, typename Interface>
Target *RHIBackendCast(Interface *object) noexcept {
  static_assert(std::is_base_of_v<Interface, Target>);
  if (!object || object->GetBackend() != Backend ||
      object->GetImplementationType() != GetRHIImplementationType<Target>()) {
    return nullptr;
  }
  return static_cast<Target *>(object);
}

/** Const-preserving overload of RHIBackendCast. */
template <typename Target, RHIBackend Backend, typename Interface>
const Target *RHIBackendCast(const Interface *object) noexcept {
  static_assert(std::is_base_of_v<Interface, Target>);
  if (!object || object->GetBackend() != Backend ||
      object->GetImplementationType() != GetRHIImplementationType<Target>()) {
    return nullptr;
  }
  return static_cast<const Target *>(object);
}

} // namespace leisure
