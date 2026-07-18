#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <string_view>
#include <vector>

namespace leisure {

/** Stable ownership category attached to engine CPU allocations. */
enum class MemoryTag : uint8_t {
  General,
  Engine,
  Scene,
  Rendering,
  Resources,
  Physics,
  Audio,
  UI,
  Serialization,
  Temporary,
  Count,
};

constexpr size_t kMemoryTagCount = static_cast<size_t>(MemoryTag::Count);

/** Returns the stable profiler name for an allocation tag. */
std::string_view MemoryTagName(MemoryTag tag);

/** Current and peak counters for one allocation category. */
struct MemoryTagSnapshot {
  uint64_t live_bytes = 0;
  uint64_t peak_bytes = 0;
  uint64_t live_allocations = 0;
  uint64_t total_allocations = 0;
};

/** Engine-tracked and operating-system process CPU memory. */
struct CPUMemorySnapshot {
  bool process_metrics_available = false;
  uint64_t process_resident_bytes = 0;
  uint64_t process_private_bytes = 0;
  uint64_t tracked_live_bytes = 0;
  uint64_t tracked_peak_bytes = 0;
  uint64_t tracked_live_allocations = 0;
  uint64_t tracked_total_allocations = 0;
  std::array<MemoryTagSnapshot, kMemoryTagCount> tags{};
};

/** Common aligned allocation boundary used by engine-owned allocators. */
class IMemoryAllocator {
public:
  virtual ~IMemoryAllocator() = default;
  virtual void *Allocate(size_t size, size_t alignment,
                         MemoryTag tag = MemoryTag::General) = 0;
  virtual void Deallocate(void *memory) = 0;
};

/** Thread-safe tagged general allocator backed by the platform C++ heap. */
class GeneralAllocator final : public IMemoryAllocator {
public:
  GeneralAllocator() = default;
  ~GeneralAllocator() override = default;

  void *Allocate(size_t size, size_t alignment,
                 MemoryTag tag = MemoryTag::General) override;
  void Deallocate(void *memory) override;
  CPUMemorySnapshot GetTrackedSnapshot() const;

private:
  struct AtomicTagStats {
    std::atomic<uint64_t> live_bytes{0};
    std::atomic<uint64_t> peak_bytes{0};
    std::atomic<uint64_t> live_allocations{0};
    std::atomic<uint64_t> total_allocations{0};
  };
  std::array<AtomicTagStats, kMemoryTagCount> tag_stats_{};
  std::atomic<uint64_t> live_bytes_{0};
  std::atomic<uint64_t> peak_bytes_{0};
  std::atomic<uint64_t> live_allocations_{0};
  std::atomic<uint64_t> total_allocations_{0};
};

/** Resettable bump allocator for frame-local and scratch data. */
class LinearArena final : public IMemoryAllocator {
public:
  LinearArena(IMemoryAllocator &upstream, size_t capacity,
              MemoryTag backing_tag = MemoryTag::Temporary);
  ~LinearArena() override;
  LinearArena(const LinearArena &) = delete;
  LinearArena &operator=(const LinearArena &) = delete;

  void *Allocate(size_t size, size_t alignment,
                 MemoryTag tag = MemoryTag::Temporary) override;
  void Deallocate(void *memory) override;
  void Reset();
  size_t Capacity() const { return capacity_; }
  size_t Used() const { return cursor_; }
  size_t PeakUsed() const { return peak_used_; }

private:
  IMemoryAllocator *upstream_ = nullptr;
  std::byte *memory_ = nullptr;
  size_t capacity_ = 0;
  size_t cursor_ = 0;
  size_t peak_used_ = 0;
};

/** Fixed-size thread-safe object pool for hot homogeneous allocations. */
class PoolAllocator final : public IMemoryAllocator {
public:
  PoolAllocator(IMemoryAllocator &upstream, size_t block_size,
                size_t block_count,
                MemoryTag backing_tag = MemoryTag::General);
  ~PoolAllocator() override;
  PoolAllocator(const PoolAllocator &) = delete;
  PoolAllocator &operator=(const PoolAllocator &) = delete;

  void *Allocate(size_t size, size_t alignment,
                 MemoryTag tag = MemoryTag::General) override;
  void Deallocate(void *memory) override;
  size_t BlockSize() const { return block_size_; }
  size_t Capacity() const { return block_count_; }
  size_t FreeCount() const;

private:
  IMemoryAllocator *upstream_ = nullptr;
  std::byte *memory_ = nullptr;
  size_t block_size_ = 0;
  size_t block_count_ = 0;
  std::vector<void *> free_blocks_;
  mutable std::mutex mutex_;
};

/** std::pmr adapter that preserves the allocator's ownership tag. */
class TaggedMemoryResource final : public std::pmr::memory_resource {
public:
  TaggedMemoryResource(IMemoryAllocator &allocator, MemoryTag tag)
      : allocator_(&allocator), tag_(tag) {}

private:
  void *do_allocate(size_t bytes, size_t alignment) override;
  void do_deallocate(void *memory, size_t, size_t) override;
  bool do_is_equal(const std::pmr::memory_resource &other) const noexcept
      override {
    return this == &other;
  }

  IMemoryAllocator *allocator_ = nullptr;
  MemoryTag tag_ = MemoryTag::General;
};

/** Long-lived engine memory-system settings. */
struct MemorySystemConfig {
  size_t frame_arena_bytes = 4u * 1024u * 1024u;
};

/** Engine-owned entry point for general, frame, and process memory telemetry. */
class MemorySystem {
public:
  explicit MemorySystem(const MemorySystemConfig &config = {});
  ~MemorySystem() = default;
  MemorySystem(const MemorySystem &) = delete;
  MemorySystem &operator=(const MemorySystem &) = delete;

  GeneralAllocator &General() { return general_; }
  const GeneralAllocator &General() const { return general_; }
  LinearArena &FrameArena() { return *frame_arena_; }
  void BeginFrame();
  CPUMemorySnapshot GetSnapshot() const;

private:
  GeneralAllocator general_;
  std::unique_ptr<LinearArena> frame_arena_;
};

} // namespace leisure
