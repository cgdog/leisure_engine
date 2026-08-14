#include "leisure/core/memory.h"

#include "core/fatal_error.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <new>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <Psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <unistd.h>
#include <cstdio>
#endif

namespace leisure {
namespace {

constexpr uint64_t kAllocationMagic = 0x4c4549535552454dull;

struct AllocationHeader {
  uint64_t magic = kAllocationMagic;
  void *raw = nullptr;
  uint64_t size = 0;
  MemoryTag tag = MemoryTag::General;
};

void UpdatePeak(std::atomic<uint64_t> *peak, uint64_t value) {
  uint64_t previous = peak->load(std::memory_order_relaxed);
  while (previous < value &&
         !peak->compare_exchange_weak(previous, value,
                                      std::memory_order_relaxed)) {
  }
}

void QueryProcessMemory(CPUMemorySnapshot *snapshot) {
  if (!snapshot) {
    return;
  }
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS_EX counters{};
  counters.cb = sizeof(counters);
  if (GetProcessMemoryInfo(
          GetCurrentProcess(),
          reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
          sizeof(counters))) {
    snapshot->process_metrics_available = true;
    snapshot->process_resident_bytes = counters.WorkingSetSize;
    snapshot->process_private_bytes = counters.PrivateUsage;
  }
#elif defined(__APPLE__)
  mach_task_basic_info_data_t info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
    snapshot->process_metrics_available = true;
    snapshot->process_resident_bytes = info.resident_size;
    snapshot->process_private_bytes = info.virtual_size;
  }
#elif defined(__linux__)
  long total_pages = 0;
  long resident_pages = 0;
  if (FILE *statm = std::fopen("/proc/self/statm", "r")) {
    if (std::fscanf(statm, "%ld %ld", &total_pages, &resident_pages) == 2) {
      const long page_size = sysconf(_SC_PAGESIZE);
      if (page_size > 0) {
        snapshot->process_metrics_available = true;
        snapshot->process_resident_bytes =
            static_cast<uint64_t>(resident_pages) * page_size;
        snapshot->process_private_bytes =
            static_cast<uint64_t>(total_pages) * page_size;
      }
    }
    std::fclose(statm);
  }
#endif
}

} // namespace

std::string_view MemoryTagName(MemoryTag tag) {
  constexpr std::array<std::string_view, kMemoryTagCount> names = {
      "General",      "Engine", "Scene",         "Rendering",
      "Resources",    "Physics", "Audio",         "UI",
      "Serialization", "Temporary",
  };
  const size_t index = static_cast<size_t>(tag);
  return index < names.size() ? names[index] : "Invalid";
}

void *GeneralAllocator::Allocate(size_t size, size_t alignment, MemoryTag tag) {
  if (size == 0 || alignment == 0 || !std::has_single_bit(alignment) ||
      static_cast<size_t>(tag) >= kMemoryTagCount) {
    return nullptr;
  }
  alignment = std::max(alignment, alignof(AllocationHeader));
  if (size > std::numeric_limits<size_t>::max() - alignment -
                 sizeof(AllocationHeader)) {
    return nullptr;
  }
  const size_t raw_size = size + alignment - 1 + sizeof(AllocationHeader);
  auto *raw = static_cast<std::byte *>(::operator new(raw_size, std::nothrow));
  if (!raw) {
    return nullptr;
  }
  const uintptr_t begin =
      reinterpret_cast<uintptr_t>(raw + sizeof(AllocationHeader));
  const uintptr_t aligned = (begin + alignment - 1) & ~(alignment - 1);
  auto *header = reinterpret_cast<AllocationHeader *>(aligned) - 1;
  *header = {
      .magic = kAllocationMagic,
      .raw = raw,
      .size = size,
      .tag = tag,
  };

  AtomicTagStats &stats = tag_stats_[static_cast<size_t>(tag)];
  const uint64_t live =
      stats.live_bytes.fetch_add(size, std::memory_order_relaxed) + size;
  stats.live_allocations.fetch_add(1, std::memory_order_relaxed);
  stats.total_allocations.fetch_add(1, std::memory_order_relaxed);
  UpdatePeak(&stats.peak_bytes, live);
  const uint64_t total_live =
      live_bytes_.fetch_add(size, std::memory_order_relaxed) + size;
  live_allocations_.fetch_add(1, std::memory_order_relaxed);
  total_allocations_.fetch_add(1, std::memory_order_relaxed);
  UpdatePeak(&peak_bytes_, total_live);
  return reinterpret_cast<void *>(aligned);
}

void GeneralAllocator::Deallocate(void *memory) {
  if (!memory) {
    return;
  }
  auto *header = reinterpret_cast<AllocationHeader *>(memory) - 1;
  if (header->magic != kAllocationMagic ||
      static_cast<size_t>(header->tag) >= kMemoryTagCount) {
    return;
  }
  AtomicTagStats &stats = tag_stats_[static_cast<size_t>(header->tag)];
  stats.live_bytes.fetch_sub(header->size, std::memory_order_relaxed);
  stats.live_allocations.fetch_sub(1, std::memory_order_relaxed);
  live_bytes_.fetch_sub(header->size, std::memory_order_relaxed);
  live_allocations_.fetch_sub(1, std::memory_order_relaxed);
  void *raw = header->raw;
  header->magic = 0;
  ::operator delete(raw);
}

CPUMemorySnapshot GeneralAllocator::GetTrackedSnapshot() const {
  CPUMemorySnapshot snapshot;
  snapshot.tracked_live_bytes = live_bytes_.load(std::memory_order_relaxed);
  snapshot.tracked_peak_bytes = peak_bytes_.load(std::memory_order_relaxed);
  snapshot.tracked_live_allocations =
      live_allocations_.load(std::memory_order_relaxed);
  snapshot.tracked_total_allocations =
      total_allocations_.load(std::memory_order_relaxed);
  for (size_t i = 0; i < tag_stats_.size(); ++i) {
    const AtomicTagStats &source = tag_stats_[i];
    MemoryTagSnapshot &destination = snapshot.tags[i];
    destination.live_bytes =
        source.live_bytes.load(std::memory_order_relaxed);
    destination.peak_bytes =
        source.peak_bytes.load(std::memory_order_relaxed);
    destination.live_allocations =
        source.live_allocations.load(std::memory_order_relaxed);
    destination.total_allocations =
        source.total_allocations.load(std::memory_order_relaxed);
  }
  return snapshot;
}

LinearArena::LinearArena(IMemoryAllocator &upstream, size_t capacity,
                         MemoryTag backing_tag)
    : upstream_(&upstream), capacity_(capacity) {
  memory_ = static_cast<std::byte *>(
      upstream_->Allocate(capacity_, alignof(std::max_align_t), backing_tag));
  if (!memory_) {
    capacity_ = 0;
  }
}

LinearArena::~LinearArena() {
  if (upstream_ && memory_) {
    upstream_->Deallocate(memory_);
  }
}

void *LinearArena::Allocate(size_t size, size_t alignment, MemoryTag) {
  if (!memory_ || size == 0 || alignment == 0 ||
      !std::has_single_bit(alignment)) {
    return nullptr;
  }
  const size_t aligned_cursor = (cursor_ + alignment - 1) & ~(alignment - 1);
  if (aligned_cursor > capacity_ || size > capacity_ - aligned_cursor) {
    return nullptr;
  }
  void *result = memory_ + aligned_cursor;
  cursor_ = aligned_cursor + size;
  peak_used_ = std::max(peak_used_, cursor_);
  return result;
}

void LinearArena::Deallocate(void *) {}

void LinearArena::Reset() { cursor_ = 0; }

PoolAllocator::PoolAllocator(IMemoryAllocator &upstream, size_t block_size,
                             size_t block_count, MemoryTag backing_tag)
    : upstream_(&upstream),
      block_size_(std::max(block_size, sizeof(void *))),
      block_count_(block_count) {
  const size_t alignment = alignof(std::max_align_t);
  block_size_ = (block_size_ + alignment - 1) & ~(alignment - 1);
  if (block_count_ == 0 ||
      block_size_ > std::numeric_limits<size_t>::max() / block_count_) {
    block_count_ = 0;
    return;
  }
  memory_ = static_cast<std::byte *>(upstream_->Allocate(
      block_size_ * block_count_, alignment, backing_tag));
  if (!memory_) {
    block_count_ = 0;
    return;
  }
  free_blocks_.reserve(block_count_);
  for (size_t i = block_count_; i > 0; --i) {
    free_blocks_.push_back(memory_ + (i - 1) * block_size_);
  }
}

PoolAllocator::~PoolAllocator() {
  if (upstream_ && memory_) {
    upstream_->Deallocate(memory_);
  }
}

void *PoolAllocator::Allocate(size_t size, size_t alignment, MemoryTag) {
  if (size == 0 || size > block_size_ || alignment == 0 ||
      alignment > alignof(std::max_align_t) || !std::has_single_bit(alignment)) {
    return nullptr;
  }
  std::scoped_lock lock(mutex_);
  if (free_blocks_.empty()) {
    return nullptr;
  }
  void *result = free_blocks_.back();
  free_blocks_.pop_back();
  return result;
}

void PoolAllocator::Deallocate(void *memory) {
  if (!memory || !memory_) {
    return;
  }
  const uintptr_t address = reinterpret_cast<uintptr_t>(memory);
  const uintptr_t begin = reinterpret_cast<uintptr_t>(memory_);
  const uintptr_t end = begin + block_size_ * block_count_;
  if (address < begin || address >= end || (address - begin) % block_size_ != 0) {
    return;
  }
  std::scoped_lock lock(mutex_);
  free_blocks_.push_back(memory);
}

size_t PoolAllocator::FreeCount() const {
  std::scoped_lock lock(mutex_);
  return free_blocks_.size();
}

void *TaggedMemoryResource::do_allocate(size_t bytes, size_t alignment) {
  void *memory = allocator_->Allocate(bytes, alignment, tag_);
  if (!memory) {
    detail::FailFast("TaggedMemoryResource allocation failed");
  }
  return memory;
}

void TaggedMemoryResource::do_deallocate(void *memory, size_t, size_t) {
  allocator_->Deallocate(memory);
}

MemorySystem::MemorySystem(const MemorySystemConfig &config) {
  frame_arena_ =
      std::make_unique<LinearArena>(general_, config.frame_arena_bytes,
                                    MemoryTag::Temporary);
}

void MemorySystem::BeginFrame() { frame_arena_->Reset(); }

CPUMemorySnapshot MemorySystem::GetSnapshot() const {
  CPUMemorySnapshot snapshot = general_.GetTrackedSnapshot();
  QueryProcessMemory(&snapshot);
  return snapshot;
}

} // namespace leisure
