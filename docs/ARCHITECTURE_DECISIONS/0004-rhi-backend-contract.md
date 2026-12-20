# ADR 0004: RHI Backend Contract

Status: Accepted
Date: 2026-07-18

## Context

The original public RHI grew around Vulkan. It exposed binary semaphores,
queue-family indices, duplicate texture/vertex formats, location-only vertex
attributes, coarse resource states, SPIR-V-shaped shader payloads, and a public
push-constant operation. Metal could only approximate parts of that contract,
and a D3D12 implementation would have required fake native concepts.

The engine targets Vulkan on Windows/Linux/macOS, Metal on macOS, and D3D12 on
Windows. Emscripten builds target browser WebGPU. The public API describes engine behavior and data lifetime.
Native synchronization, descriptor, resource-state, and shader mechanisms stay
inside each backend.

## Decision

### Queue, synchronization, and presentation

- Devices expose logical `Graphics`, `Compute`, and `Copy` queues through
  `IRHICommandQueue`. A backend returns `nullptr` for an unsupported optional
  queue and reports the corresponding capability as unsupported.
- `RHISubmitInfo` contains command buffers, timeline-fence wait/signal points,
  and an optional opaque present token. Command buffers do not submit
  themselves.
- `IRHITimelineFence` values are monotonic. CPU waits name the required value;
  resettable public fences and public binary semaphores do not exist.
- Swapchain acquisition returns a move-only `RHIAcquiredImage`. Its
  `IRHIPresentToken` is created by the swapchain, consumed exactly once by queue
  submission/presentation, and cannot be inspected by upper layers.
- `WaitIdle()` is an explicit diagnostic or shutdown operation. Ordinary
  upload, rendering, presentation, and deferred destruction must use fence
  values instead of hidden whole-device stalls.
- Vulkan queue-family indices and native queue objects are backend-private.

### Resources, formats, and states

- `RHIFormat` is the single public format namespace for textures, attachments,
  depth/stencil views, and vertex attributes. Backend conversion tables are
  explicit and do not rely on matching enum values.
- `RHIBufferDesc` declares size, usage, `RHIMemoryClass`, initial bytes, and a
  debug name. Static data defaults to GPU-only memory plus staging; CPU-to-GPU
  and GPU-to-CPU memory are selected only for their stated update/readback use.
- Buffer states distinguish vertex, index, constant, shader read/write, copy
  source/destination, and indirect argument use. Texture states distinguish
  shader read/write, color attachment, depth read/write, copy
  source/destination, and present use.
- RenderGraph remains the upper-layer source of intended state. Backends map
  those states to native barriers and track enough state to diagnose invalid
  transitions.

### Vertex input and pipelines

- Every vertex attribute has an engine `RHIVertexSemantic`, semantic index,
  location, binding, offset, and format. Vulkan consumes the location; D3D12
  consumes the semantic name/index. Backends must not guess semantics from
  locations.
- Graphics pipelines describe each color attachment independently, including
  format, blend state, and write mask. Depth format and sample count are
  explicit. This is required for heterogeneous MRT pipelines and D3D12 PSOs.
- Unsupported topology, rasterization, format, or sampling behavior is reported
  through capabilities or pipeline-creation failure; it is never silently
  substituted.

### Shader artifacts, reflection, and transient data

- `RHIShaderArtifact` carries exactly one concrete target (`SPIRV`, `MetalMSL`,
  `DXIL` or `WGSL`) using a byte-oriented binary payload or target source. `Unknown`
  is only an invalid/default sentinel; a backend never infers a target.
- Slang is the sole source of normalized shader reflection. Renderer layout and
  offline manifest metadata share the compiled artifact identity. RHI backends
  consume normalized bind-group/pipeline layouts and must not implement a
  second DXIL, SPIR-V, or MSL reflection parser.
- Logical combined image/sampler bindings retain both the texture binding and
  an optional native sampler binding. They are often the same in Vulkan, but
  DXIL uses independent `t#` and `s#` namespaces and may pair (for example)
  `t5` with `s0`. A backend must not infer the sampler register from the texture
  register.
- Matrix layout is explicitly column-major in both Slang CLI compilation and
  library sessions. The D3D12 baseline profile is Shader Model 6.0; higher
  profiles require a queried capability and a separate permutation identity.
- Public command recording uses `SetTransientShaderData`. The operation means
  short-lived per-draw/per-dispatch bytes and does not promise Vulkan push
  constants or D3D12 root constants. Vulkan may use push constants, Metal may
  use set-bytes storage, and D3D12 uses frame-local upload memory plus a root
  CBV. A future true root-constant feature needs a separate explicit contract.

### Native interop and capabilities

- Public RHI headers contain no Vulkan, Metal, D3D12, DXGI, Win32, or Objective-C
  types. Necessary tooling interop lives in backend-specific implementation or
  explicit extension/debug interfaces.
- `RHIBackendCapabilities` is authoritative for optional compute/copy queues,
  timestamps, format features, descriptor indexing/bindless behavior, texture
  compression, and swapchain features. Tests may skip only on a reported
  optional capability; baseline features may not silently skip.

## Consequences

- The factory chooses a compiled table of constructors once per resource
  request. Devices and swapchains have explicit initialization. A failed
  resource allocation must never receive a live renderer handle.
- Browser WebGPU uses a single ordered queue and completion serials. Timed
  waits suspend the Wasm stack. Canvas images live for one frame, while frame
  slots are logical retirement indices. A successful present drops the view
  and lets the browser composite it. No native GPU type enters public headers.
- WebGPU material bindings come from offline WGSL reflection. Group 0 carries
  explicit texture, sampler and buffer slots. Group 1 holds a dynamic uniform
  range backed by per-command upload pages. A descriptor write invalidates
  the cached immutable group. The next bind constructs its replacement.
- Render texture resize preserves layers, mips, usage, clear hints and the
  public handle. Frame-slot retirement protects the old allocation.
- Vulkan retains binary acquire/present semaphores and queue-family selection
  internally while exposing timeline submission to the engine.
- Metal and D3D12 can implement the same public lifetime and submission model
  without fabricating Vulkan objects.
- Some abstractions intentionally remain implementation-flexible: transient
  shader data, logical combined image/sampler bindings, and present tokens map
  to different native mechanisms.
- D3D12 caches unique sampler descriptors in its bounded shader-visible sampler
  heap; a bind group references cached GPU handles instead of copying a sampler
  table per draw. Frame-fenced bind-group retirement returns resource
  descriptor ranges to a merging allocator.
- API changes are source-breaking. No deprecated compatibility layer is kept;
  engine, examples, editor, and games migrate together.
- New backend work must extend common conformance tests before backend-specific
  behavior is accepted.

## Validation

- Build and run offscreen conformance for device/capabilities, timeline
  submission, buffer upload/readback, texture upload/readback, render targets,
  depth, heterogeneous MRT, compute, bind groups, and timestamps.
- Run opt-in window conformance for acquire/submit/present token ownership,
  resize, capture, minimize/restore, VSync, and tearing where supported.
- Compile the full shader set for every enabled target, verify normalized
  reflection/layout hashes, and include an asymmetric matrix case.
- Build Vulkan on Windows/Linux and Vulkan/Metal on macOS after public RHI
  changes. Platform-native headers must remain absent from unsupported builds.
- Use `docs/RHI_CONFORMANCE_TEST_PLAN.md` and
  `docs/D3D12_RHI_INTEGRATION_PLAN.md` as the detailed rollout and acceptance
  matrices.
