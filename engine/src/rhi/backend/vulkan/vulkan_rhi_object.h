#pragma once

#include "leisure/rhi/rhi_object.h"

namespace leisure {

template <typename Target, typename Interface>
Target *AsVulkan(Interface *object) noexcept {
  return RHIBackendCast<Target, RHIBackend::Vulkan>(object);
}

template <typename Target, typename Interface>
const Target *AsVulkan(const Interface *object) noexcept {
  return RHIBackendCast<Target, RHIBackend::Vulkan>(object);
}

} // namespace leisure
