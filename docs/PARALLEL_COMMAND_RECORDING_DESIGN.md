# Parallel Secondary Command Recording Design

## Purpose

This document defines the long-term, backend-neutral design for parallel
graphics command recording in Leisure Engine. It replaces the former
`record_secondary_command_buffers` placeholder with a real RHI contract and a
renderer implementation for D3D12, Vulkan, and Metal.

The feature is not allowed to change visibility, sorting, batching, material,
attachment, barrier, or submitted-draw semantics. A controlled benchmark may
toggle multithreaded rendering, but every other input and rendered-work count
must remain identical.

## Current-state findings

The renderer previously parallelized only immutable visibility preparation.
Pipeline resolution, bind-group allocation, push-data construction, automatic
instancing, and command recording all ran on the calling thread.

The existing RHI exposed only one undifferentiated `IRHICommandBuffer`:

- D3D12 always allocated a direct command list and allocator;
- Vulkan always allocated a primary command buffer from one device-global
  command pool, which cannot be externally synchronized by several recording
  threads;
- Metal always created one ordinary render command encoder;
- render-pass begin calls had no inline-versus-secondary contents contract;
- queue submission did not reject secondary command buffers.

Calling the old `ExecuteDrawCall` concurrently would also be invalid. It can
create pipeline variants, allocate and retain bind groups, update renderer
containers, and write `PerformanceStats`.

## Canonical RHI contract

### Command-buffer levels

`RHICommandBufferLevel` has `Primary` and `Secondary` values. Devices create a
command buffer from an `RHICommandBufferDesc`; callers do not select a native
API object. Only primary command buffers may be submitted to a queue, emit
resource barriers, begin/end a render pass, dispatch compute work, or write
frame timestamp queries.

A secondary command buffer records graphics state and draw commands inherited
from one active primary render pass. It is never submitted directly.

### Rendering contents and inheritance

Every RHI render-pass begin operation accepts `RHIRenderingContents`:

- `Inline`: draw commands are recorded on the primary command buffer;
- `SecondaryCommandBuffers`: draw commands are recorded on secondary command
  buffers and later executed by the primary.

`RHISecondaryCommandBufferBeginInfo` identifies the active primary command
buffer and carries `RHIRenderingInheritanceInfo`: ordered color formats, depth
format, sample count, and view mask. The information is backend-neutral and is
part of pipeline/render-pass compatibility.

The primary executes an ordered list through `ExecuteSecondaryCommandBuffers`.
The list order is the draw order. Empty lists and mixed devices/levels are
errors. Queue submission rejects a secondary command buffer.

### Native mapping

| RHI concept | D3D12 | Vulkan | Metal |
| --- | --- | --- | --- |
| Secondary command buffer | `ID3D12GraphicsCommandList` bundle with a bundle allocator | `VK_COMMAND_BUFFER_LEVEL_SECONDARY` | child `MTLRenderCommandEncoder` owned by an active `MTLParallelRenderCommandEncoder` |
| Secondary render inheritance | active direct-list render targets plus RHI validation | `VkCommandBufferInheritanceRenderingInfo` | render-pass descriptor owned by the parallel encoder |
| Execute ordered secondaries | `ExecuteBundle` | `vkCmdExecuteCommands` | child encoder creation order; primary execution call validates completion |
| Parallel pass begin | normal OM attachment setup | dynamic rendering with `VK_RENDERING_CONTENTS_SECONDARY_COMMAND_BUFFERS_BIT` | `parallelRenderCommandEncoder` |

Vulkan command buffers own independent resettable command pools. No command
pool is accessed by two recording threads. Metal creates every child encoder on
the calling thread before worker recording begins; workers touch only their own
child encoder. D3D12 bundle allocators and lists are likewise independent.

## Renderer architecture

### Immutable prepared commands

The calling thread converts each final post-instancing `DrawCall` into a
`PreparedDrawCommand`. Preparation performs all operations that mutate or may
mutate renderer state:

- material resolution and schema migration;
- concrete pipeline-variant resolution;
- descriptor/bind-group allocation and writes;
- texture-sampling transform resolution;
- transient shader-data construction;
- mesh/submesh validation and final draw arguments;
- viewport/scissor computation and triangle accounting.

The prepared packet contains only stable RHI pointers, immutable byte arrays,
bind-group references retained by the frame slot, and scalar draw arguments.
Worker code only calls command-buffer recording methods. It does not access
renderer resource maps, allocate descriptors, or update performance counters.

### Scheduling and lifetime

One persistent renderer worker pool handles visibility jobs and command-record
jobs. Jobs use a tagged context pointer and completion token; no closure or
heap allocation is required to enqueue work.

Secondary command buffers are pooled per frame-in-flight slot. A slot cursor is
reset only after the Engine has waited for that slot's fence. A command buffer
is never reset and reused twice in one frame because D3D12 and Vulkan GPU
execution can still reference it after the primary has recorded the execute
operation.

For a scene view, prepared commands are split into contiguous ranges. The job
count is bounded by configured work granularity, worker capacity, final draw
count, and the per-pass maximum. All secondary buffers are begun on the calling
thread, worker jobs record and end them, and the primary executes them in range
order. The calling thread helps drain jobs while waiting.

The renderer falls back to inline recording before beginning the render pass
when the backend lacks support, threading is disabled, secondary recording is
disabled, or the predicted work is below threshold. The prediction is the
previous completed frame's maximum post-instancing draw count, not source
object count. This deliberately adds one frame of hysteresis when workload
changes, while avoiding secondary-list overhead when thousands of objects
collapse into only a few instanced draws. A failure after a parallel pass has
begun is a frame error rather than a semantic-changing inline retry.

### Pass coverage

The first production integration covers scene color/MRT passes, including
multiple views and automatic instancing. RenderGraph barriers, attachment
clear/load/store operations, fullscreen passes, compute, timestamps, and pass
begin/end remain primary commands. Depth/shadow pass parallelization uses the
same prepared-command machinery and is enabled after the scene path passes the
three-backend conformance gate.

Opaque and skybox order remains stable. Transparent commands remain globally
back-to-front sorted before partitioning. Secondary ranges are executed in the
same order as the serial command sequence.

## Configuration and statistics

`RenderThreadingConfig` defines independent visibility and command-recording
granularity:

- `enabled` controls the worker pool;
- `worker_count` selects workers, with zero using the hardware policy;
- `min_draws_per_job` and `max_jobs_per_pass` control visibility work;
- `record_secondary_command_buffers` controls secondary recording;
- `min_draws_per_recording_job` controls its useful-work threshold;
- `max_secondary_command_buffers_per_pass` bounds native command lists.

`RenderThreadingStats` publishes:

- visibility job count and time;
- secondary command-buffer and record-job counts;
- prepared/recorded draw counts;
- calling-thread command preparation time;
- total record wall time and included wait/help time;
- explicit fallback reason.

The Performance overlay and fixed-frame report expose the same measurements.
Worker CPU time is not summed as frame time; the wall interval is the primary
comparison metric.

## Validation and acceptance

The implementation is complete only when all of the following evidence exists:

1. RHI conformance renders an offscreen image from at least two secondary
   command buffers and validates readback on every compiled backend.
2. D3D12 and Vulkan Release builds compile the public contract and all examples;
   Metal sources implement and source-audit the same contract, followed by a
   native macOS gate when available.
3. The `multithreaded_rendering` controlled A/B reports identical source,
   visible, submitted, instanced-batch, instanced-object, and draw-reduction
   counts.
4. When secondary recording is eligible, the report shows nonzero secondary
   buffers, prepared/recorded draw counts, preparation time, record wall time,
   and wait time.
5. Transparent ordering, RenderGraph barriers, attachment load/store behavior,
   GPU timestamps, overlay ordering, and screenshots remain unchanged.
6. Validation layers/debug layers report no command-pool, allocator, bundle,
   render-encoder, or command-buffer lifetime errors.

## Deferred extensions

- Parallel depth/shadow recording after scene-pass validation.
- Per-worker command-list cost history for adaptive partitioning.
- Pipeline/material sorting inside opaque equivalence classes.
- GPU-driven indirect generation when measurement shows CPU recording remains
  a material frame cost.
