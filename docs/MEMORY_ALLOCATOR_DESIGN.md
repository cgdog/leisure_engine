# Memory Allocation and Telemetry Design

## Purpose

This document defines the long-term CPU allocation, GPU memory telemetry, and
Performance integration architecture for Leisure Engine. It deliberately does
not preserve allocator API compatibility: ownership and allocation lifetime are
made explicit so the engine can evolve without hidden global-heap behavior.

The design separates three measurements that must never be conflated:

1. allocator-owned CPU bytes, which the engine can attribute and control;
2. process resident/virtual memory, which includes third-party and platform
   allocations outside the engine allocator;
3. GPU heap budget/usage and engine GPU-resource bytes, which have different
   meanings on discrete and unified-memory systems.

## Pre-implementation findings

- CPU containers use the default C++ allocator; there is no engine allocator,
  lifetime arena, tag, peak accounting, or allocation-failure policy.
- Performance snapshots contain frame/draw/CPU/GPU timing but no memory data.
- Vulkan already uses VMA 3.3.0 and D3D12 uses D3D12MA 3.2.0; both expose heap
  budgets, but the RHI does not publish them.
- Metal creates resources directly and can expose device working-set metrics.
- RenderGraph has a transient resource pool with logical byte telemetry, which
  is useful but is not a replacement for native heap usage/budget.
- GPU resource descriptors have debug names and memory classes, providing the
  necessary attribution boundary.

## CPU allocator architecture

### Stable allocation interface

`IMemoryAllocator` is the engine allocation primitive. It exposes aligned
`Allocate(size, alignment, tag)`, header-backed `Deallocate(pointer)`, and an
immutable `CPUMemorySnapshot`. Allocation failure is explicit: non-throwing calls
return null, while typed helpers throw `std::bad_alloc` only at the C++
container boundary.

`MemoryTag` is a closed engine taxonomy: General, Engine, Scene, Rendering,
Resources, Physics, Audio, UI, Serialization, and Temporary.
Every allocation is charged to exactly one tag. Adding a tag requires updating
the Performance/report formatting tests.

The general allocator uses an aligned platform allocation upstream and embeds a
validated header containing size, alignment, tag, allocator identity, and a
debug cookie and original upstream pointer. This first implementation establishes the permanent contract,
correct accounting, corruption checks, and replacement boundary. Its upstream
can later become a segregated-page allocator without changing users.

### Lifetime allocators

The memory system owns specialized allocators instead of forcing all workloads
through the general heap:

- `LinearArena`: monotonic block allocation with checkpoints and bulk reset for
  frame/pass/job scratch;
- `PoolAllocator<T>`: fixed-size slot pages for stable high-churn object types;
- `MemoryResource`: a `std::pmr::memory_resource` adapter over any
  `IMemoryAllocator` and tag;
- `TaggedAllocator<T>`: an STL allocator for containers whose ABI should not
  depend on PMR objects.

Arena blocks are charged to the arena's owner tag once; suballocations are
reported separately as used/peak arena bytes without double-counting committed
memory. Arena reset never walks object destructors, so it accepts only trivially
destructible scratch data or objects whose destruction is handled explicitly.

### Memory system and thread behavior

`MemorySystem` is Engine-owned, not an unbounded process singleton. Engine
initialization creates it before subsystems and destruction happens after all
subsystems release their memory. Allocators may be passed explicitly to
subsystems. A read-only global accessor is permitted only for diagnostics and
third-party callback bridges.

Accounting uses per-tag atomics for live bytes/count, peak bytes/count, total
allocated bytes/count, and failed allocations. Allocation/deallocation does not
take the snapshot mutex. Snapshot collection copies counters once per frame.

Frame arenas are indexed by frame-in-flight slot and worker index. A slot resets
only after its GPU fence and worker jobs complete. This mirrors transient RHI
resource lifetime and prevents use-after-reset during asynchronous recording.

### Process memory

Platform code records process resident and virtual/commit bytes:

- Windows: `GetProcessMemoryInfo`;
- Linux: `/proc/self/statm` with a documented fallback;
- macOS: `task_info`.

Process values are observational and never used to free allocator memory.

## GPU memory contract

`IRHIDevice::GetMemorySnapshot` returns backend-neutral `RHIMemorySnapshot`:

- `available` and `allocator_details_available` distinguish device budget data
  from allocator-level block/allocation counters;

- validity and unified-memory flags;
- device-local and host-visible heap usage/budget;
- engine buffer/texture committed byte estimates and live resource counts;
- optional allocator block/allocation bytes when the native allocator exposes
  both;
- timestamp/sample serial for diagnostics.

Native mapping:

- D3D12 queries `IDXGIAdapter3::QueryVideoMemoryInfo` for local/non-local
  segment usage/budget and D3D12MA budgets for allocation/block details.
- Vulkan aggregates `vmaGetHeapBudgets` by physical memory properties. A heap
  with `VK_MEMORY_HEAP_DEVICE_LOCAL_BIT` contributes to device-local totals;
  host-visible-only heaps contribute to host totals. UMA is derived from memory
  types/heaps rather than assumed from platform.
- Metal reports `currentAllocatedSize` as device allocation usage and
  `recommendedMaxWorkingSetSize` as the working-set budget when available.
  Apple unified-memory devices set the unified flag and do not duplicate usage
  into a fictitious discrete host heap.

Backend resource wrappers register logical buffer/texture bytes at successful
creation and unregister them at destruction. Compressed texture sizes include
block geometry, every mip, and every layer. Native budget usage remains the
authoritative heap pressure metric because allocation granularity, aliasing,
driver resources, swapchains, and residency make logical resource bytes differ.

## Performance integration

`PerformanceSnapshot` contains a `PerformanceMemorySnapshot` with:

- allocator live/peak/total bytes and allocation counts;
- per-tag summaries;
- process resident/virtual bytes;
- GPU heap and engine-resource fields from `RHIMemorySnapshot`;
- RenderGraph transient pool occupancy;
- validity flags so unsupported measurements display as unavailable instead of
  zero.

`Engine` samples CPU/process/GPU memory once near frame completion, after
rendering has created frame transients and before publishing the Performance
snapshot. The collector receives immutable snapshots; UI code never queries a
native device.

The Performance panel presents compact MiB values:

- CPU tracked live/peak and allocation count;
- process resident/virtual;
- GPU local usage/budget and percentage;
- GPU host/shared usage/budget when distinct;
- engine buffer/texture bytes and counts;
- a collapsible per-tag table when ToolUI supports it.

Fixed-frame JSON uses integer byte fields to remain lossless and a versioned
schema. Examples that already emit performance reports automatically gain the
memory object; `multithreaded_rendering` also displays the compact snapshot.

## Implementation stages

### Implemented foundation (2026-07)

- `MemorySystem`, `GeneralAllocator`, `LinearArena`, `PoolAllocator`, and
  `TaggedMemoryResource` are public and covered by focused unit tests.
- `Engine` owns the memory system and resets its frame arena only after the
  current frame-slot fence has completed.
- `PerformanceSnapshot` and the ToolUI Performance panel publish OS process
  memory, engine-tracked live/peak bytes and allocation counts, and RHI GPU
  memory usage/budget/allocator counters.
- D3D12 uses D3D12MA local/non-local budgets, Vulkan uses VMA device-local heap
  budgets, and Metal uses current allocated size plus recommended working set.
- Example perf report schema v6 persists the CPU/GPU memory snapshot.

The remaining stages below are migration work, not permission to bypass the
implemented allocator boundary for new hot-path ownership.

### Stage 1: contracts and accounting

1. Add allocator/tag/snapshot APIs and the general aligned allocator.
2. Add linear arena, PMR/STL adapters, corruption/alignment/accounting tests.
3. Create Engine-owned `MemorySystem`; expose immutable snapshots.
4. Extend `PerformanceStats`, fixed-frame reports, and Performance UI.

### Stage 2: native GPU telemetry

1. Add `RHIMemorySnapshot` to the RHI device contract.
2. Implement D3D12MA/DXGI, VMA/Vulkan, and Metal queries.
3. Add resource byte/count tracking and conformance invariants.
4. Include RenderGraph transient-pool telemetry without double-counting it as
   additional native heap use.

### Stage 3: engine migration

1. Move renderer visibility, automatic-instancing, prepared-command, and
   RenderGraph compile scratch to frame/worker arenas.
2. Move Scene/ResourceManager stable objects to tagged pools or allocator-aware
   containers.
3. Pass allocators to physics, audio, UI, serialization, and asset pipelines at
   their ownership boundaries; classify unavoidable third-party allocations as
   External via process-minus-tracked diagnostics.
4. Add high-watermark budgets and optional allocation-event capture for tools.

### Stage 4: policy and optimization

1. Add per-tag soft/hard budgets and failure callbacks outside allocation locks.
2. Replace the general allocator upstream with measured size-class pages if
   platform-heap contention or fragmentation warrants it.
3. Add frame-to-frame leak trend and GPU budget-pressure warnings.
4. Add allocator event streaming to an offline trace without enabling it in
   normal Release builds.

## Validation and acceptance

1. Unit tests cover alignment through over-aligned types, zero/large sizes,
   live/peak/total counters, tags, arena checkpoint/reset, PMR containers,
   multithreaded accounting, and allocation failure.
2. PerformanceStats tests prove memory snapshots are copied atomically into the
   completed frame and validity is preserved.
3. RHI conformance proves memory snapshots are internally consistent before,
   during, and after temporary buffer/texture lifetime on each compiled backend.
4. D3D12 and Vulkan Release builds and all examples compile; representative
   display smokes show nonzero CPU and GPU memory data. Metal receives native
   source and later macOS runtime validation.
5. Repeated fixed-frame runs do not show monotonically growing tracked live
   bytes once caches and transient pools reach steady state.
6. `tools/check_shared_ptr_allowlist.py`, focused tests, RenderGraph tests, RHI
   conformance, and representative rendering screenshots remain clean.
