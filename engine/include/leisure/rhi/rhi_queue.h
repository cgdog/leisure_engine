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

/** A paired GPU queue timestamp and the native monotonic host counter.
 * On Windows the host counter is QueryPerformanceCounter. A supported
 * backend returns the number of valid low device bits. UINT64_MAX means the
 * backend supplied no numerical bound on calibration error.
 */
struct RHIQueueClockSample {
  uint64_t device_tick = 0;
  uint64_t host_tick = 0;
  uint64_t maximum_deviation_ns = UINT64_MAX;
  uint32_t device_valid_bits = 0;
};

/** Submission interface owned by an RHI device. */
class IRHICommandQueue : public IRHIObject {
public:
  virtual ~IRHICommandQueue() = default;
  virtual RHIQueueType GetType() const = 0;
  virtual bool Submit(const RHISubmitInfo &submit_info) = 0;
  virtual bool WaitIdle() = 0;

  /** Samples the clock used by timestamp queries recorded on this queue. */
  virtual bool SampleClock(RHIQueueClockSample &out) {
    (void)out;
    return false;
  }

protected:
  IRHICommandQueue() = default;
};

} // namespace leisure
