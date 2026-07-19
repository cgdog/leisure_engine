# Multithreaded Rendering Optimization and Controlled Benchmark

## Purpose

This document defines the current CPU-rendering optimization pass and the
controlled experiment used by `multithreaded_rendering`. The benchmark must
measure worker-assisted draw visibility preparation, not a mixture of
threading and unrelated batching changes.

The renderer's current multithreaded path partitions immutable `DrawCall`
snapshots across a persistent worker pool. Workers perform layer filtering,
mesh validation, frustum culling, render-queue classification, transparent
distance calculation, and backend graphics command recording. The calling
thread still resolves pipelines, allocates/writes bind groups, builds transient
shader data, uploads automatic-instance data, and emits immutable prepared draw
packets before worker recording begins. See
[`PARALLEL_COMMAND_RECORDING_DESIGN.md`](PARALLEL_COMMAND_RECORDING_DESIGN.md)
for the RHI and ownership contract.

## Baseline and original comparison defect

A 240-frame Windows D3D12 Release run with 8,000 source objects produced the
following representative result before this pass:

| Mode | FPS | Frame CPU | Scene extraction | RenderFrame CPU | Scene draws |
| --- | ---: | ---: | ---: | ---: | ---: |
| Threading enabled | 22.66 | 44.13 ms | 24.69 ms | 15.67 ms | 32 |
| Threading disabled | 6.98 | 143.22 ms | 25.93 ms | 111.71 ms | 7,874 |

This was not a valid threading comparison. The enabled path also applied CPU
automatic instancing, reducing 7,874 visible objects to 32 scene submissions,
while the disabled path submitted every visible draw independently. The large
FPS difference primarily measured draw-call reduction.

The enabled-path breakdown also showed where the remaining CPU time went:

- worker visibility preparation: approximately 3.26 ms;
- automatic instancing and transient upload: approximately 6.23 ms;
- scene update and immutable frame extraction: approximately 24.69 ms.

`worker_wait_time_ms` is a subset of `prepare_cpu_time_ms`, not an additional
cost. The calling thread helps drain the queue while waiting.

## Controlled-experiment contract

Single-threaded and multithreaded samples must keep all of the following
identical:

- scene contents, transforms, camera, resolution, backend, and build type;
- active object count, culling settings, animation settings, and materials;
- render passes, queue filtering, automatic-instancing eligibility, and
  transient instance-buffer uploads;
- source, visible, submitted, instanced-batch, and instanced-object counts;
- worker-count and job-size configuration, except that workers are inactive in
  the single-threaded phase.

The only mode-changing operation is
`Engine::SetMultithreadedRenderingEnabled(bool)`. Automatic instancing is an
independent renderer optimization and therefore runs in both modes.

The example provides an automated A/B run with a warm-up period for each phase,
a fixed sample window, locked comparison controls, and a result table. The
stress action establishes 20,000 static objects before either phase begins. A
result is comparable only if source, visible, submitted, instanced-batch,
instanced-object, and draw-reduction counts match between phases. The reported
speedup is single-threaded average CPU frame time divided by multithreaded
average CPU frame time. The renderer's visibility-prepare scope is also
reported because total FPS includes non-parallel scene extraction, automatic
instancing, RHI recording, and presentation.

The final Windows D3D12 Release validation intentionally expands the CLI
benchmark material palette so the same 20,000 source objects and 14,821 visible
objects produce 512 post-instancing draws. This exercises native secondary
recording instead of the normal interactive palette's 32 draws, which stays
inline because secondary overhead would exceed useful work.

Across 120 measured frames per phase, work comparability passed. CPU frame time
improved from 112.342 ms to 111.292 ms (1.009x), and visibility preparation
improved from 6.548 ms to 5.479 ms (1.195x). The multithreaded phase used eight
secondary command buffers per pass, with 4.149 ms calling-thread command
preparation and 2.067 ms command-record wall/wait time. The modest end-to-end
gain is the important result: serial scene extraction remained approximately
80 ms and dominates this OOP scene workload. The benchmark artifact reports
command preparation, recording, wait, and secondary-list counts separately so
future scene-extraction and descriptor-cache work can be measured honestly.

### 2026-07-19 cross-backend follow-up

The performance example now explicitly disables VSync and graphics validation,
so Vulkan and D3D12 measure the same Release presentation policy. A default
interactive configuration must not be used to compare an uncapped Vulkan
MAILBOX path with a synchronized D3D12 swap interval.

The follow-up pass also made two backend-neutral hot-path changes:

- Scene caches stable built-in Camera/Light/MeshRenderer component addresses,
  collects lights and draws in one hierarchy traversal, and reuses
  `RenderFrameData` vector capacity across frames.
- All compatible automatic-instance batches in a pass are packed into one
  transient buffer. Each representative draw binds a validated byte range via
  `instance_buffer_offset`. This replaces one transient GPU allocation per
  batch without changing submitted-draw semantics.

The controlled 20,000-object A/B comparison remained comparable after the
change:

| Backend | Before MT CPU | After MT CPU | After scene extraction | After RenderFrame |
| --- | ---: | ---: | ---: | ---: |
| Vulkan | 221.52 ms | 106.43 ms | 60.99 ms | 44.99 ms |
| D3D12 | 217.81 ms | 117.10 ms | 62.74 ms | 53.26 ms |

At the normal 8,000-object workload, the packed upload reduced in-flight
transient buffers from 96 to 3 on both backends. D3D12 GPU allocations fell
from 112 to 19 and allocator blocks from 58 to 10. Measured FPS changed from
14.66/13.93 (Vulkan/D3D12) to 21.94/21.67, leaving no material backend FPS gap
for that workload. Scene extraction remains the largest serial cost and is the
next architecture target; see `WORLD_ARCHITECTURE_REVIEW.md` and
`HYBRID_ECS_DESIGN.md`.

## Implemented optimization plan

### 1. Decouple automatic instancing from threading

Both the serial and parallel visibility paths feed the same queue filter and
the same `BuildAutoInstancedDraws` stage. Threading statistics are populated in
both modes so the controlled comparison can validate equal work. Automatic-
instancing CPU time is recorded independently from visibility preparation.

### 2. Make draw snapshots cheaper and safer

An immutable `DrawCall` stores its computed `model_matrix` rather than copying
the mutable scene `Transform`. This removes hierarchy pointers, child-vector
state, local/world matrix duplication, and dirty state from every extracted
draw. Renderer culling, sorting, instancing, and push-constant binding consume
the matrix directly.

### 3. Reduce worker scheduling and allocation overhead

The renderer retains preparation scratch storage between passes. Per-job chunk
vectors and merged transparent/skybox storage are cleared and reused. Job count
is bounded by source work, `max_jobs_per_pass`, and twice the active worker
count. This keeps enough work available for load balancing without producing
dozens of tiny jobs that cannot add useful parallelism.

### 4. Reduce automatic-instancing lookup work

Pipeline handles are cached by material handle within a scene pass. A scene
with thousands of draws sharing a small material palette resolves each material
pipeline once rather than once per visible draw. Batch scratch vectors and maps
are also retained between sequential scene passes.

Compatible batches share one packed transient instance buffer per pass. Draws
bind only their own byte range, so the transient pool retains one buffer per
frame slot instead of one allocation per material/mesh batch.

### 5. Improve observability

`RenderThreadingStats` reports visibility preparation and automatic instancing
for either mode. `active` continues to mean that worker jobs ran; `fallback`
means threading was requested but the renderer used serial preparation. The
example exposes the controlled A/B result and its comparability check instead
of presenting unlike draw counts as a threading speedup.

## Acceptance criteria

1. Toggling threading does not change visible or submitted rendering semantics.
2. A/B phases report matching source, visible, submitted, instanced-batch,
   instanced-object, and draw-reduction counts.
3. Transparent ordering remains stable by distance and original source index.
4. Small scenes and unavailable worker pools fall back to the serial path.
5. D3D12 Release builds and the fixed-frame example complete without renderer
   errors; backend-neutral public data and RHI contracts remain unchanged.
6. Performance evaluation uses averaged CPU scopes and frame samples after
   warm-up. A screenshot frame or one instantaneous FPS value is not accepted
   as a benchmark.

## Deferred work

The following are separate architecture stages and are not claimed by the
current implementation:

- parallel scene hierarchy update and `RenderFrameData` extraction;
- persistent instance batches that avoid rebuilding and uploading unchanged
  instance data every frame;
- pipelining simulation, extraction, and rendering across different frames.

These stages require explicit ownership, resource lifetime, synchronization,
and backend-conformance designs before implementation.
