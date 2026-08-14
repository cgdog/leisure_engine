#pragma once

#include <cstdint>
#include <vector>

#include "leisure/rhi/rhi_object.h"

namespace leisure {

class IRHICommandBuffer;
class IRHIPresentToken;
class IRHITimelineFence;

/** Logical GPU queue capabilities exposed by the backend. */
enum class RHIQueueType : uint8_t {
  Graphics,
  Compute,
  Copy,
};

/** One timeline-fence value used as a queue wait or signal. */
struct RHIFencePoint {
  IRHITimelineFence *fence = nullptr;
  uint64_t value = 0;
};

/** Complete backend-independent queue submission. */
struct RHISubmitInfo {
  std::vector<IRHICommandBuffer *> command_buffers;
  std::vector<RHIFencePoint> wait_fences;
  std::vector<RHIFencePoint> signal_fences;
  /** Optional acquire/present synchronization owned by a swapchain image. */
  IRHIPresentToken *present_token = nullptr;
};

/** Submission interface owned by an RHI device. */
class IRHICommandQueue : public IRHIObject {
public:
  virtual ~IRHICommandQueue() = default;
  virtual RHIQueueType GetType() const = 0;
  virtual bool Submit(const RHISubmitInfo &submit_info) = 0;
  virtual bool WaitIdle() = 0;

protected:
  IRHICommandQueue() = default;
};

} // namespace leisure
