#include "rhi/backend/d3d12/d3d12_fence_policy.h"

#include <cstdint>
#include <limits>

#include <gtest/gtest.h>

namespace leisure::d3d12_detail {
namespace {

TEST(D3D12FencePolicyTest, RejectsDeviceRemovedSentinel) {
  EXPECT_FALSE(IsUsableCompletedFenceValue(
      std::numeric_limits<uint64_t>::max(), 1));
}

TEST(D3D12FencePolicyTest, RequiresRequestedTimelineValue) {
  EXPECT_FALSE(IsUsableCompletedFenceValue(6, 7));
  EXPECT_TRUE(IsUsableCompletedFenceValue(7, 7));
  EXPECT_TRUE(IsUsableCompletedFenceValue(8, 7));
}

}  // namespace
}  // namespace leisure::d3d12_detail
