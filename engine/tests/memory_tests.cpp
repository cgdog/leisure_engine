#include <leisure/core/memory.h>

#include <cstdint>
#include <memory_resource>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

TEST(MemoryTest, GeneralAllocatorTracksTagsAlignmentAndLifetime) {
  GeneralAllocator allocator;
  void *scene = allocator.Allocate(123, 64, MemoryTag::Scene);
  void *rendering = allocator.Allocate(257, 256, MemoryTag::Rendering);
  ASSERT_NE(scene, nullptr);
  ASSERT_NE(rendering, nullptr);
  EXPECT_EQ(reinterpret_cast<uintptr_t>(scene) % 64, 0u);
  EXPECT_EQ(reinterpret_cast<uintptr_t>(rendering) % 256, 0u);

  CPUMemorySnapshot snapshot = allocator.GetTrackedSnapshot();
  EXPECT_EQ(snapshot.tracked_live_bytes, 380u);
  EXPECT_EQ(snapshot.tracked_live_allocations, 2u);
  EXPECT_EQ(snapshot.tags[static_cast<size_t>(MemoryTag::Scene)].live_bytes,
            123u);
  EXPECT_EQ(snapshot.tags[static_cast<size_t>(MemoryTag::Rendering)].live_bytes,
            257u);

  allocator.Deallocate(scene);
  allocator.Deallocate(rendering);
  snapshot = allocator.GetTrackedSnapshot();
  EXPECT_EQ(snapshot.tracked_live_bytes, 0u);
  EXPECT_EQ(snapshot.tracked_live_allocations, 0u);
  EXPECT_EQ(snapshot.tracked_total_allocations, 2u);
  EXPECT_EQ(snapshot.tracked_peak_bytes, 380u);
}

TEST(MemoryTest, LinearArenaResetsWithoutReallocatingBackingStorage) {
  GeneralAllocator upstream;
  LinearArena arena(upstream, 256);
  void *first = arena.Allocate(64, 16);
  void *second = arena.Allocate(160, 32);
  EXPECT_NE(first, nullptr);
  EXPECT_NE(second, nullptr);
  EXPECT_EQ(arena.Allocate(64, 16), nullptr);
  const size_t peak = arena.PeakUsed();

  arena.Reset();
  EXPECT_EQ(arena.Used(), 0u);
  EXPECT_EQ(arena.Allocate(64, 16), first);
  EXPECT_EQ(arena.PeakUsed(), peak);
}

TEST(MemoryTest, TrackedPeakIsMaximumConcurrentTotalNotSumOfTagPeaks) {
  GeneralAllocator allocator;
  void *scene = allocator.Allocate(100, 16, MemoryTag::Scene);
  ASSERT_NE(scene, nullptr);
  allocator.Deallocate(scene);
  void *rendering = allocator.Allocate(200, 16, MemoryTag::Rendering);
  ASSERT_NE(rendering, nullptr);

  const CPUMemorySnapshot snapshot = allocator.GetTrackedSnapshot();
  EXPECT_EQ(snapshot.tracked_live_bytes, 200u);
  EXPECT_EQ(snapshot.tracked_peak_bytes, 200u);
  EXPECT_EQ(snapshot.tags[static_cast<size_t>(MemoryTag::Scene)].peak_bytes,
            100u);
  EXPECT_EQ(snapshot.tags[static_cast<size_t>(MemoryTag::Rendering)].peak_bytes,
            200u);
  allocator.Deallocate(rendering);
}

TEST(MemoryTest, PoolAllocatorReusesFixedBlocks) {
  GeneralAllocator upstream;
  PoolAllocator pool(upstream, 48, 2, MemoryTag::Resources);
  void *first = pool.Allocate(32, alignof(std::max_align_t));
  void *second = pool.Allocate(48, alignof(std::max_align_t));
  EXPECT_NE(first, nullptr);
  EXPECT_NE(second, nullptr);
  EXPECT_EQ(pool.FreeCount(), 0u);
  EXPECT_EQ(pool.Allocate(1, 1), nullptr);
  pool.Deallocate(first);
  EXPECT_EQ(pool.FreeCount(), 1u);
  EXPECT_EQ(pool.Allocate(32, alignof(std::max_align_t)), first);
}

TEST(MemoryTest, TaggedPmrResourceUsesRequestedCategory) {
  GeneralAllocator allocator;
  {
    TaggedMemoryResource resource(allocator, MemoryTag::UI);
    std::pmr::vector<uint64_t> values(&resource);
    values.resize(128, 42);
    const CPUMemorySnapshot snapshot = allocator.GetTrackedSnapshot();
    EXPECT_GT(snapshot.tags[static_cast<size_t>(MemoryTag::UI)].live_bytes, 0u);
  }
  EXPECT_EQ(allocator.GetTrackedSnapshot().tracked_live_bytes, 0u);
}

TEST(MemoryTest, MemorySystemPublishesProcessAndFrameArenaState) {
  MemorySystem memory({.frame_arena_bytes = 1024});
  EXPECT_NE(memory.FrameArena().Allocate(128, 16), nullptr);
  EXPECT_GT(memory.GetSnapshot().tracked_live_bytes, 0u);
  memory.BeginFrame();
  EXPECT_EQ(memory.FrameArena().Used(), 0u);
}

} // namespace
} // namespace leisure
