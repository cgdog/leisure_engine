#pragma once

#include <cstdint>
#include <limits>

namespace leisure::d3d12_detail {

/** D3D12 reports UINT64_MAX when GetCompletedValue detects device removal. */
constexpr bool IsUsableCompletedFenceValue(uint64_t completed,
                                           uint64_t requested) {
  return completed != std::numeric_limits<uint64_t>::max() &&
         completed >= requested;
}

}  // namespace leisure::d3d12_detail
