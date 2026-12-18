#pragma once

#include "core/startup_trace.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_queue.h"

#include <cmath>
#include <optional>

namespace leisure::detail {

// A query pool may expose a wrapping device counter. The shortest signed
// difference is unambiguous only within half the counter's range.
inline std::optional<double> SignedDeviceTickDifference(uint64_t tick,
                                                        uint64_t reference,
                                                        uint32_t valid_bits) {
  if (valid_bits == 0 || valid_bits > 64)
    return std::nullopt;
  const uint64_t mask = UINT64_MAX >> (64u - valid_bits);
  const uint64_t half = uint64_t{1} << (valid_bits - 1u);
  const uint64_t delta = (tick - reference) & mask;
  if (delta == half)
    return std::nullopt;
  return delta < half ? static_cast<double>(delta)
                      : -static_cast<double>((reference - tick) & mask);
}

class GpuFrameTrace {
public:
  GpuFrameTrace(IRHIDevice &device, uint32_t slot_count, uint64_t generation)
      : queries_(device.CreateTimestampQueryPool(slot_count * 2)),
        slots_(slot_count), generation_(generation) {
    WriteStartupTrace("engine.gpu_trace.begin",
                      "generation=" + std::to_string(generation_) +
                      ";slots=" + std::to_string(slot_count) +
                      ";queries=" + std::to_string(queries_ != nullptr));
  }

  void Begin(uint32_t slot, IRHICommandBuffer &commands) {
    Slot &state = slots_[slot];
    state = {};
    state.marked = queries_ && commands.ResetTimestampQueries(queries_.get(), slot * 2, 2) &&
                   commands.WriteTimestamp(queries_.get(), slot * 2);
  }

  void End(uint32_t slot, IRHICommandBuffer &commands) {
    Slot &state = slots_[slot];
    if (state.marked)
      state.marked = commands.WriteTimestamp(queries_.get(), slot * 2 + 1) &&
                     commands.ResolveTimestampQueries(queries_.get(), slot * 2, 2);
  }

  void Submitted(uint32_t slot, uint64_t fence, int64_t before, int64_t after) {
    auto &state = slots_[slot];
    state.fence = fence;
    state.submit_begin = before;
    state.submit_end = after;
  }

  void Collect(uint32_t slot, uint64_t fence, uint64_t completed_before,
               uint64_t completed_after, int64_t wait_begin, int64_t wait_end,
               IRHICommandQueue &queue) {
    Slot &state = slots_[slot];
    if (fence == 0 || state.fence != fence || completed_after == UINT64_MAX ||
        completed_after < fence)
      return;

    auto row = "generation=" + std::to_string(generation_) +
               ";slot=" + std::to_string(slot) +
               ";fence=" + std::to_string(fence) +
               ";submit_begin=" + std::to_string(state.submit_begin) +
               ";submit_end=" + std::to_string(state.submit_end) +
               ";wait_begin=" + std::to_string(wait_begin) +
               ";wait_end=" + std::to_string(wait_end) +
               ";completed_before=" + std::to_string(completed_before) +
               ";completed_after=" + std::to_string(completed_after);
    if (state.marked && queries_->GetResults(&ticks_, slot * 2, 2) &&
        ticks_.size() == 2) {
      row += ";device_begin=" + std::to_string(ticks_[0]) +
             ";device_end=" + std::to_string(ticks_[1]) +
             ";period_ns=" + std::to_string(queries_->GetTimestampPeriodNanoseconds());
      // Measure calibration separately. The sampled host value must fall in
      // this capture interval before any translated timestamp is published.
      const auto base = startup_trace_detail::ReadCounter();
      RHIQueueClockSample sample;
      const bool calibrated = queue.SampleClock(sample);
      const auto end = startup_trace_detail::ReadCounter();
      const auto hz = startup_trace_detail::ReadFrequency();
      if (calibrated && hz > 0 && base > 0 && end >= base &&
          sample.host_tick >= static_cast<uint64_t>(base) &&
          sample.host_tick <= static_cast<uint64_t>(end)) {
        const auto begin_delta = SignedDeviceTickDifference(
            ticks_[0], sample.device_tick, sample.device_valid_bits);
        const auto end_delta = SignedDeviceTickDifference(
            ticks_[1], sample.device_tick, sample.device_valid_bits);
        const auto qpc_per_gpu_tick = queries_->GetTimestampPeriodNanoseconds() *
                                      (static_cast<double>(hz) / 1e9);
        if (begin_delta && end_delta && *end_delta >= *begin_delta &&
            std::isfinite(qpc_per_gpu_tick) && qpc_per_gpu_tick > 0.0) {
          row += ";anchor_qpc=" + std::to_string(sample.host_tick) +
                 ";begin_offset_qpc=" + std::to_string(*begin_delta * qpc_per_gpu_tick) +
                 ";end_offset_qpc=" + std::to_string(*end_delta * qpc_per_gpu_tick) +
                 ";calibrate_begin=" + std::to_string(base) +
                 ";calibrate_end=" + std::to_string(end) +
                 ";max_deviation_ns=" + std::to_string(sample.maximum_deviation_ns) +
                 ";valid_bits=" + std::to_string(sample.device_valid_bits);
        }
      }
    }
    WriteStartupTrace("engine.gpu_trace.frame", row);
    state = {};
  }

private:
  struct Slot {
    uint64_t fence = 0;
    int64_t submit_begin = 0;
    int64_t submit_end = 0;
    bool marked = false;
  };
  std::unique_ptr<IRHITimestampQueryPool> queries_;
  std::vector<Slot> slots_;
  std::vector<uint64_t> ticks_;
  uint64_t generation_ = 0;
};

} // namespace leisure::detail
