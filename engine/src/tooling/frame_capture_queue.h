#pragma once

#include "core/utf8_path.h"
#include "leisure/core/engine.h"
#include "leisure/core/logger.h"
#include "leisure/rhi/rhi_image_readback.h"
#include "tooling/screenshot_writer.h"
#include <array>
#include <chrono>
#include <future>
#include <utility>

namespace leisure::tooling {

// Engine-thread state. Only tightly packed CPU pixels and the output path
// cross to a worker. No command list, allocator, renderer or fence does.
class FrameCaptureQueue {
public:
  uint64_t Request(std::string path, bool optical) {
    std::filesystem::path resolved;
    if (!ResolveCapturePath(path, resolved))
      return 0;
    Slot *idle = nullptr;
    unsigned matching = 0;
    for (auto &slot : slots_) {
      if (!slot.id) {
        if (!idle)
          idle = &slot;
        continue;
      }
      if (SameCapturePath(slot.resolved, resolved))
        return 0;
      if (slot.phase == Phase::Requested && optical == slot.optical)
        ++matching;
    }
    if (!idle || matching >= (optical ? 1u : 2u))
      return 0;
    idle->path = std::move(path);
    idle->resolved = std::move(resolved);
    idle->optical = optical;
    idle->id = ++serial_;
    ++count_;
    return idle->id;
  }

  FrameCaptureStatus Status(uint64_t id) const {
    if (id) {
      for (const auto &slot : slots_)
        if (slot.id == id)
          return FrameCaptureStatus::Pending;
      for (const auto &result : history_)
        if (result.id == id)
          return result.status;
    }
    return FrameCaptureStatus::Unknown;
  }

  bool Empty() const { return count_ == 0; }
  bool Requested() const {
    for (const auto &slot : slots_)
      if (slot.id && slot.phase == Phase::Requested)
        return true;
    return false;
  }

  // The per-frame source is immutable after Record. An unsubmitted copy
  // never enters the pollable state, including on command-list failure.
  template <class RecordCopy> bool Record(RecordCopy record) {
    bool needs_synchronous_read = false;
    for (auto &slot : slots_) {
      if (!slot.id || slot.phase != Phase::Requested)
        continue;
      const auto started = Clock::now();
      slot.staging = record(slot.optical);
      needs_synchronous_read |= !slot.staging;
      slot.record_ms = Elapsed(started);
      slot.phase = Phase::Recorded;
    }
    return needs_synchronous_read;
  }

  template <class Fallback>
  void Submitted(uint64_t fence, Fallback read_synchronously) {
    for (auto &slot : slots_) {
      if (!slot.id || slot.phase != Phase::Recorded)
        continue;
      if (slot.staging) {
        slot.fence = fence;
        slot.phase = Phase::Submitted;
        spdlog::info("Frame capture staged: ticket={}, fence={}, optical={}, record_ms={:.3f}",
                     slot.id, fence, slot.optical, slot.record_ms);
      } else {
        RHISwapchainCapture pixels;
        spdlog::info("Frame capture using same-frame synchronous read: ticket={}, optical={}",
                     slot.id, slot.optical);
        slot.read_start = Clock::now();
        if (read_synchronously(slot.optical, pixels))
          Publish(slot, std::move(pixels));
        else
          Finish(slot, false, "same-frame read failed");
      }
    }
  }

  void Poll(uint64_t completed) {
    for (auto &slot : slots_) {
      if (!slot.id)
        continue;
      // D3D12 uses UINT64_MAX to signal a removed device.
      if (slot.phase == Phase::Submitted && completed != UINT64_MAX &&
          slot.fence <= completed) {
        slot.read_start = Clock::now();
        RHISwapchainCapture pixels;
        if (slot.staging->Read(pixels))
          Publish(slot, std::move(pixels));
        else
          Finish(slot, false, "staged read failed");
      }
      if (slot.id && slot.phase == Phase::Writing &&
          slot.write.wait_for(std::chrono::seconds(0)) != std::future_status::timeout)
        Collect(slot);
    }
  }

  // A resize replaces the timeline. Consume all completed GPU copies while
  // the old fence exists, but leave unrecorded requests and CPU writes alone.
  void AfterIdle(uint64_t completed, bool stopping) {
    Poll(completed);
    for (auto &slot : slots_) {
      if (!slot.id)
        continue;
      if (slot.phase == Phase::Writing) {
        if (stopping)
          Collect(slot);
      } else if (stopping || slot.phase != Phase::Requested) {
        Finish(slot, false, "frame did not complete");
      }
    }
  }

  void RejectRequests() {
    for (auto &slot : slots_)
      if (slot.id && slot.phase == Phase::Requested)
        Finish(slot, false, "overridden by legacy screenshot");
  }

private:
  using Clock = std::chrono::steady_clock;
  static double Elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
  }
  enum class Phase { Requested, Recorded, Submitted, Writing };
  struct Result {
    uint64_t id = 0;
    FrameCaptureStatus status = FrameCaptureStatus::Unknown;
  };
  using WriteResult = ScreenshotWriteResult;
  struct Slot {
    uint64_t id = 0;
    uint64_t fence = 0;
    double record_ms = 0;
    double read_ms = 0;
    Clock::time_point read_start{};
    bool optical = false;
    Phase phase = Phase::Requested;
    std::string path;
    std::filesystem::path resolved;
    std::unique_ptr<IRHIImageReadback> staging;
    std::future<WriteResult> write;
  };

  void Publish(Slot &slot, RHISwapchainCapture pixels) {
    slot.staging.reset();
    slot.read_ms = Elapsed(slot.read_start);
    auto write = [path = slot.resolved, image = std::move(pixels)]() {
      WriteResult result;
      const auto started = Clock::now();
      result.saved = WriteScreenshotAtomically(path, image.width, image.height,
                                               image.rgba8, &result.error);
      result.encode_and_write_ms = Elapsed(started);
      return result;
    };
#ifdef _WIN32
    slot.write = SubmitScreenshotWork(std::packaged_task<WriteResult()>(std::move(write)));
#elif defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
    std::promise<WriteResult> completed;
    completed.set_value(write());
    slot.write = completed.get_future();
#else
    // Permit deferred execution if a worker is unavailable.
    slot.write = std::async(std::launch::async | std::launch::deferred, std::move(write));
#endif
    if (!slot.write.valid()) {
      Finish(slot, false, "cannot schedule image encoding");
      return;
    }
    slot.phase = Phase::Writing;
  }

  void Collect(Slot &slot) {
    auto result = slot.write.get();
    if (result.saved)
      spdlog::info("Frame capture published: ticket={}, read_ms={:.3f}, write_ms={:.3f}",
                   slot.id, slot.read_ms, result.encode_and_write_ms);
    Finish(slot, result.saved, result.error);
  }

  void Finish(Slot &slot, bool saved, const std::string &reason) {
    if (saved)
      LOG_INFO("Saved screenshot '{}' (ticket={})", slot.path, slot.id);
    else
      spdlog::error("Failed to save screenshot '{}' (ticket={}): {}",
                    slot.path, slot.id, reason);
    history_[cursor_] = {slot.id, saved ? FrameCaptureStatus::Saved
                                       : FrameCaptureStatus::Failed};
    cursor_ = (cursor_ + 1) % history_.size();
    slot = Slot{};
    --count_;
  }

  std::array<Slot, 4> slots_{};
  std::array<Result, 32> history_{};
  size_t count_ = 0;
  size_t cursor_ = 0;
  uint64_t serial_ = 0;
};
} // namespace leisure::tooling
