# RHI conformance test plan

Status: 2026-07-19

This document defines the first backend conformance plan for `leisure_engine`.
The goal is to make Vulkan, Metal, and future D3D12 obey one observable RHI
contract instead of letting the renderer accidentally depend on one backend's
native behavior.

## Goals

- Run the same tests against every compiled RHI backend.
- Prefer offscreen tests that do not create a window or swapchain.
- Produce deterministic, small artifacts for failures: JSON summaries, optional
  BMP images, and backend/device names.
- Separate backend contract failures from unsupported capabilities.
- Keep native handles available only as implementation/debug escape hatches,
  not as the ordinary conformance surface.

## Non-goals

- This is not a replacement for example screenshot smoke tests.
- This is not a benchmark suite.
- This does not require D3D12 to be implemented before Vulkan/Metal contract
  gaps are visible.
- This should not force all optional backend features to exist on all hardware.
  Unsupported features must be reported through capabilities and skipped with
  an explicit reason.

## Current contract gaps

The current RHI can create buffers, textures, command buffers, pipelines, and
descriptors, and the first offscreen conformance harness now runs against both
Vulkan and Metal without creating a window. The remaining gaps are narrower
contract pieces rather than blockers for the initial suite:

- `RHIBackendCapabilities` exists on `IRHIDevice`, with Vulkan and Metal
  reporting conservative baseline capabilities. The first
  `leisure_rhi_conformance_tests` target now consumes these capabilities for
  offscreen device, buffer, texture, and render-target cases.
- Backend-neutral buffer readback exists through `IRHIBuffer::ReadData()` and
  `IRenderer::ReadBuffer()`, with Vulkan/Metal roundtrip coverage in
  `leisure_rhi_buffer_readback_tests` and `leisure_rhi_conformance_tests`.
  GPU-written buffer readback is now covered by a compute shader case using
  `Dispatch`, `ComputeMemoryBarrier`, fence wait, and `ReadData`.
- Backend-neutral texture readback exists through `IRHITexture::ReadData()`
  for textures created with `RHITextureUsage::TransferSrc`, with Vulkan/Metal
  upload/readback and render-target clear/readback coverage in
  `leisure_rhi_texture_readback_tests` and `leisure_rhi_conformance_tests`.
- Basic MRT clear/readback coverage exists in `leisure_rhi_conformance_tests`
  through the typed `BeginTextureRendering(std::vector<IRHITexture*>)` path.
  Shader-written distinct MRT outputs are now covered by a minimal graphics
  pipeline that writes red to `SV_Target0` and green to `SV_Target1`.
- Basic depth target clear/readback coverage exists in
  `leisure_rhi_conformance_tests` through the typed `BeginDepthRendering` path
  and `D32_SFLOAT` texture readback. Geometry depth test/write coverage now
  draws overlapping triangles through a minimal conformance pipeline and
  verifies that the near primitive wins and writes depth.
- Graphics secondary command buffers now have a backend-neutral allocation,
  inheritance, render-contents, ordered-execution, and primary-only submission
  contract. D3D12 Bundles, Vulkan secondary command buffers, and Metal parallel
  child encoders implement it; the offscreen ordered red/green rendering case
  validates D3D12 and Vulkan on Windows, including opt-in debug validation.
- `IRHIDevice::GetMemorySnapshot()` now exposes device usage/budget plus
  allocator details when available. The conformance consistency case validates
  positive budgets and allocator allocation/block relationships.
- The first conformance target writes `summary.json` when run with
  `--artifact-dir`; CTest writes it under
  `build/test_artifacts/rhi_conformance`, plus backend-specific summaries under
  `build/test_artifacts/rhi_conformance/vulkan` and
  `build/test_artifacts/rhi_conformance/metal` when those backends are
  compiled. Failure/skip cases now write per-case `.log` artifacts, and the
  render-target conformance case writes actual/expected BMP artifacts when an
  image mismatch occurs. Backend log streams emitted through the engine logger
  are captured per case into `.backend.log` artifacts and referenced from
  `summary.json`. The device/capability conformance case also writes
  per-backend `*.capabilities.json` artifacts that include the backend name,
  device name, capability booleans/limits, and every public
  `RHITextureFormat` feature mask as readable feature names. A no-window
  summary checker validates summary counts, required capability artifact
  schemas, referenced artifact existence, skipped/failed `case_log`
  artifacts, and backend-log count/artifact consistency through the
  `rhi_conformance_artifacts` CTest label.
- Vulkan offscreen conformance now creates a headless device by setting
  `RHIDeviceConfig::enable_presentation = false`, which skips GLFW surface
  extension discovery and swapchain device extensions. Window/swapchain tests
  now have a first minimal harness in `leisure_rhi_window_conformance`: default
  no-window self-test/dry-run coverage validates command/artifact wiring under
  `rhi_conformance_window_config`, while the real acquire-clear-capture-present
  path is registered only when `LEISURE_ENABLE_RHI_WINDOW_CONFORMANCE=ON` and
  runs under the separate `rhi_conformance_window` label. A separate summary
  checker validates the `leisure.rhi_window_conformance.summary.v1` artifact
  schema for both dry-run and opt-in display modes.
- Ordinary public RHI resource, command-buffer, swapchain, and device paths no
  longer require native `void*` handles. A typed
  `IRHICommandBuffer::BindPipeline(IRHIPipeline*)` path now exists and is used
  by conformance graphics/compute cases and renderer graphics/compute paths;
  the raw public command-buffer `BindPipeline(void*, ...)` path has been
  removed. The typed `PushConstants(IRHIPipeline*, ...)` path now also owns the
  public command-buffer push-constant flow; the raw public
  `PushConstants(void*, ...)` path has been removed.
  Native image/view rendering helpers (`BeginRendering`, `EndRendering`,
  `ClearImageView`, and `SetDepthAttachment`) have also been removed from the
  public command-buffer contract; swapchain, depth, and texture rendering now
  use typed command-buffer entry points. Pipeline native descriptor-set layout
  accessors have been removed from public `IRHIPipeline`; bind-group
  allocation now reaches those layouts through backend-private pipeline
  methods. The public native pipeline-layout accessor has also been removed;
  command-buffer push constants and bind-group binding now reach the pipeline
  layout through backend-private pipeline methods. The public pipeline native
  handle accessor has been replaced with `IRHIPipeline::IsValid()`; backend
  command buffers now downcast to backend pipeline types for native pipeline
  binding. The public buffer native handle accessor has likewise been replaced
  with `IRHIBuffer::IsValid()`; Vulkan descriptor writes now downcast to the
  backend buffer type for native `VkBuffer` access. The public sampler native
  handle accessor has also been replaced with `IRHISampler::IsValid()`;
  Vulkan descriptor writes, IBL baking, and the Vulkan ImGui layer now obtain
  native samplers from backend-private types. The public shader native handle
  accessor has been replaced with `IRHIShader::IsValid()`; Vulkan pipeline
  creation now obtains native shader modules through the backend shader type.
  The public bind-group layout native handle accessor has been replaced with
  `IRHIBindGroupLayout::IsValid()`; Vulkan/Metal bind-group pools now downcast
  typed layouts inside backend allocation paths. The public bind-group native
  allocation accessor has also been removed; Vulkan and Metal now wrap their
  native descriptor allocations in backend-private bind-group types used by
  backend command buffers, descriptor writes, and pool frees. The public
  texture native image/image-view/layer-view accessors have been replaced with
  `IRHITexture::IsValid()`; Vulkan and Metal rendering, descriptor, IBL, and
  UI paths now obtain native texture objects from backend-private texture
  types. Public swapchain color/depth native image accessors have also been
  removed; Vulkan/Metal command-buffer and UI backends now downcast to
  backend swapchain types for native drawable/image access. Public device
  native instance/device/queue/command-pool/VMA accessors have been removed;
  Vulkan/Metal implementation files now use backend-private device accessors.
  The transitional `BindDescriptorSet(IRHIPipeline*, void*)` bridge was
  removed after `IRHIBindGroup`/`BindBindGroup` became the typed binding path,
  keeping raw descriptor-set handles out of ordinary conformance compute and
  renderer material binding. The raw public command-buffer
  `BindDescriptorSet(void*, void*)` path has also been removed, leaving
  descriptor-set binding as a backend-internal implementation detail behind
  `BindBindGroup`. The unused legacy public factories
  `CreateRHIDescriptorSetLayout` and `CreateRHIDescriptorPool` have also been
  removed, so ordinary allocation entry points now use
  `CreateRHIBindGroupLayout` and `CreateRHIBindGroupPool`. The public
  `IRHIDescriptorSetLayout` compatibility interface and descriptor-pool
  `AllocateDescriptorSet(IRHIDescriptorSetLayout*)` overload have also been
  removed; backend layout objects now implement `IRHIBindGroupLayout`
  directly. The public binding description type is now
  `RHIBindGroupLayoutBinding`, and `RHIPipelineDesc` uses
  `bind_group_bindings`; descriptor terminology remains only in shader
  reflection and backend-native implementation details. Raw native descriptor
  allocation/write/free methods have been removed from the public pool
  surface, and the unused public `IRHIDescriptorPool` compatibility type has
  been removed entirely. Ordinary renderer and conformance allocation/write/
  free/reset call sites now use `IRHIBindGroupPool` and
  `CreateRHIBindGroupPool`; renderer reset terminology has likewise moved to
  `ResetBindGroupPool`. Backend RHI classes for pool/layout ownership have
  been renamed to `VulkanRHIBindGroupPool`, `MetalRHIBindGroupPool`,
  `VulkanRHIBindGroupLayout`, and `MetalRHIBindGroupLayout`. The remaining
  descriptor terminology is backend-native Vulkan/Metal allocation helper
  vocabulary or shader reflection language, not public RHI contract.
  `PushConstants(IRHIPipeline*, ...)` now also removes ordinary renderer
  push-constant call sites from direct native pipeline layout access.
  `BeginSwapchainRendering`/`EndSwapchainRendering` remove renderer
  backbuffer passes from direct swapchain native
  image/image-view/depth attachment access, and
  `SetSwapchainDepthAttachment` removes the core `Engine` command-recording
  setup from direct swapchain depth image/view access.
- `RHITextureFormat` values are now engine-owned backend-independent enum
  values rather than Vulkan `VkFormat` numbers. Vulkan conversion lives behind
  the backend-private `ToVulkanFormat`/`FromVulkanFormat` helpers, Vulkan
  device/swapchain/texture/IBL paths use those helpers instead of casts, KTX2
  `vkFormat` import is explicitly mapped in the loader, and
  `leisure_rhi_texture_format_tests` locks the public enum values plus the
  Vulkan mapping roundtrip. Backend-neutral format and format-feature name
  helpers now let diagnostics report required and actual capabilities without
  raw enum numbers.
- `rhi_constants::Format` values are now also engine-owned constants rather
  than Vulkan `VkFormat` numbers. Vulkan/Metal pipeline code continues to map
  those constants through backend switches, and
  `leisure_rhi_texture_format_tests` locks the public constants away from
  Vulkan numeric values. Vertex attributes and pipeline attachment formats
  now carry the typed `RHIFormat` enum instead of `uint32_t`, with compile-time
  test guards covering the public field types.
- Texture format capability querying now has a first typed feature mask:
  `IRHIDevice::GetTextureFormatFeatures` reports sampled, color/depth
  attachment, storage, transfer, filtering, and blit support. The old
  `SupportsTextureFormat` path now represents sampled support, and
  `ChooseSupportedTextureFormat` provides the first backend-neutral candidate
  fallback helper.
- Ordinary 8-bit ResourceManager texture uploads now use
  `ResourceManager::ChooseTextureUploadFormat`; requested sRGB uploads can
  fall back to sampled+transfer-dst UNORM when the backend lacks sampled
  uploadable sRGB support, and unsupported cases fail before creating the GPU
  texture.
- Embedded glTF 8-bit texture imports reuse the same upload format selection
  and no longer mark textures loaded if GPU texture or sampler creation fails.
- KTX2 transcode target selection and final format validation now require
  sampled+transfer-dst support, matching the subresource upload path rather
  than accepting sampled-only formats.
- HDR/EXR ResourceManager floating-point texture uploads now use
  `ChooseFloatTextureUploadFormat`; RGBA32F remains preferred, with RGBA16F
  sampled+transfer-dst fallback and CPU float32-to-float16 conversion when
  needed.
- Renderer-owned render textures now use `ChooseRenderTextureFormat` before
  GPU texture creation. The helper requires the features implied by the
  render texture descriptor: color or depth attachment, sampled access when
  requested, and linear filtering for linearly sampled targets. HDR color
  targets can fall back to renderable UNORM targets; depth targets fail
  explicitly when unsupported instead of guessing an unsafe substitute.
- Shader artifact handling has a first backend-neutral descriptor:
  `RHIShaderArtifact` carries source path, compiled path, target, entry point,
  defines, and optional in-memory target data. Renderer and conformance shader
  creation now use this descriptor, while the old `file_path + stage` factory
  remains as a compatibility wrapper. Renderer reflection now has a
  file-stamped in-memory layout cache keyed by backend, source path, and entry
  point. Shader artifacts now also have a stable cache key that includes stage,
  target, source/compiled path, entry point, permutation key, sorted defines,
  debug-info flag, and in-memory target data hashes. `ShaderCompiler` now has
  a first disk artifact cache helper for stable cache paths, artifact
  descriptor -> cache path conversion, and source/artifact freshness checks.
  Metal runtime MSL compilation, Metal IBL baker MSL compilation, and the
  legacy Vulkan shader module SPIR-V path now use artifact cache paths.
  Artifact defines/debug-info settings now flow into Slang compile arguments.
  Cached artifact freshness now recursively scans quoted shader includes and
  rejects cache hits when an include is missing or newer than the artifact.
  The artifact cache now has age/size cleanup policy and opportunistic
  one-time cleanup when persistent cache paths are used. Offline SPIR-V
  artifacts now have `engine/shaders/shader_artifacts.json`, generated by
  `tools/shader_artifact_manifest.py` and validated by a no-window CTest lane.
  Remaining shader work is extending this policy beyond Vulkan SPIR-V into
  target-specific MSL/DXIL artifact and reflection metadata.
- Window/platform/swapchain interop now has two typed descriptors:
  `WindowNativeHandle` records the native handle type before exposing the
  underlying pointer, and `RHINativeSurface` carries the typed surface
  descriptor into `IRHISwapchain::Initialize`. Vulkan/Metal swapchain creation
  no longer takes `IWindow*`; both swapchain and ImGui backend initialization
  validate the GLFW handle type before casting. The legacy `GetNativeWindow()`
  path remains only as a compatibility wrapper.
- KTX2 compressed texture import now uses typed resource-side helpers for
  BasisU transcode target selection and final upload format selection. Both
  paths require sampled+transfer-dst support and KTX2 sRGB file formats can
  fall back to their matching UNORM upload format, matching the ordinary
  8-bit texture compatibility policy. The RGBA32 BasisU transcode fallback is
  now also treated as a supported target only when both R8G8B8A8 linear and
  sRGB sampled uploads are available, so devices without an uploadable
  fallback fail before transcoding with a targeted diagnostic.
- Post-processing and deferred transient render textures now feed their actual
  selected texture format back into initial pipeline creation through a shared
  texture-format-to-pipeline-format helper. This keeps R16F fallback devices
  from failing pipeline creation before render texture fallback can run.
- RenderGraph now exposes a first compile-inspection result with ordered pass
  names/original indices and resource first/last-use spans. This does not
  allocate transient resources yet, but it gives future barrier and aliasing
  work a testable compiled-graph boundary.
- RenderGraph compile inspection also reports cross-pass resource access
  transitions for write/read hazards. This is still an inspection-level plan,
  not backend barrier emission, but it is the first explicit bridge from
  dependency sorting to barrier planning.
- RenderGraph transition records now map into backend-neutral resource barrier
  states (`ShaderRead`, `ColorAttachment`, `DepthAttachment`, `Present`) so
  future backends can consume a clear access-state plan instead of inferring
  barriers from pass names.
- RenderGraph compile inspection now also records declared transient texture
  descriptors, explicit imported texture metadata, and the imported texture
  handles actually used by passes. This still does not allocate GPU resources,
  but it gives load/store/clear, barrier emission, and aliasing work a concrete
  resource-desc surface to test against.
- RenderGraph attachment declarations now carry explicit load/store/clear ops
  into the compiled graph. Legacy pass declarations remain `Unspecified`, while
  new passes can declare load, clear, or dont-care behavior without yet changing
  backend render-pass execution.
- RenderGraph compile inspection now records transient and imported buffer
  descriptors alongside texture descriptors. Buffer read/write declarations
  participate in dependency sorting, lifetime tracking, transition inspection,
  and backend-neutral buffer read/write barrier states.
- RenderGraph resource lifetime records now expose each resource's initial and
  final backend-neutral state, giving later backend barrier emission a
  per-resource entry/exit contract instead of only pairwise transitions.
- RenderGraph compile results now provide a stable debug dump covering passes,
  transient/imported resources, resource lifetimes, transitions, barriers, and
  attachment load/store/clear declarations.
- RenderGraph compile results now include a `RenderGraphCompiledBarrierPlan`
  that groups per-resource state spans with cross-pass barriers into the shape
  future RHI barrier emission should consume.
- RenderGraph barrier plans now also expose per-pass barrier batches, and
  `RenderGraph::Execute` can invoke an optional emission hook immediately
  before each target pass. This still does not record backend barriers, but it
  fixes the command-buffer consumption order as a testable contract.
- RHI command buffers now expose a backend-neutral `ResourceBarrier` entry
  point for texture and buffer barriers. Vulkan records texture transitions and
  buffer memory barriers, Metal records texture state and compute encoder
  memory barriers, and the renderer wires RenderGraph imported texture/buffer
  barrier batches into that command-buffer path.
- RenderGraph compile results now expose a first transient allocation and
  aliasing plan. Compatible transient textures or buffers with non-overlapping
  lifetimes share allocation slots in the compiled inspection result, while
  overlapping lifetimes remain separate.
- RenderGraph backbuffer writes now compile as color-attachment pass uses with
  explicit Present-to-ColorAttachment entry barriers and ColorAttachment-to-
  Present exit barriers. The existing swapchain helpers still perform the real
  backend transitions, but the compiled graph now expresses the intended state
  boundaries.
- RHI command buffers now expose explicit attachment load/store/clear
  operations for swapchain and texture rendering. Existing clear-color helper
  paths translate into those ops, and renderer color/backbuffer passes now call
  the explicit contract for their current clear/load behavior.
- `RenderGraph::Execute` now exposes compiled pass order/index and current pass
  attachment ops through `RenderGraphContext`. Scene, MRT, fullscreen, runtime
  overlay, ToolUI, editor viewport, and render-texture graph passes declare
  explicit attachment behavior and feed the compiled ops into renderer pass
  setup before the RHI attachment contract is called.
- Depth-only rendering now has an explicit `RHIAttachmentOps` overload and a
  renderer `DepthRenderPassDesc`. Shadow graph passes feed compiled depth
  attachment ops into the descriptor path, so depth-only passes share the same
  load/store/clear contract as scene and fullscreen passes.
- RenderGraph execution now has a first real transient allocation path:
  allocation slots create renderer-owned transient textures/buffers for the
  current frame slot, execute callbacks can resolve transient handles to real
  handles, and transient resource barriers are remapped to those real handles
  before the renderer emits RHI barriers.
- Renderer transient resources now have a first fence-safe pool: frame-slot
  transient textures/buffers are returned to free lists when the slot is
  released, later graph executions reuse matching descriptors by handle, and
  the free pool now has a first fixed byte-budget plus idle-release eviction
  policy so it cannot grow without bound during long-running sessions.
  Transient buffers support bounded oversized reuse by policy. Transient
  textures expose the same kind of opt-in policy and telemetry, default to
  exact descriptor matching, and now refresh renderer logical extents when an
  attachment-only oversized allocation is reused. Sampled oversized reuse is
  still rejected, but `TextureSamplingRegion` now exposes logical/physical
  extent, UV scale, and subrect metadata through `TextureInfo` and
  `TextureBindingInfo`; Vulkan/Metal ToolUI image previews consume that
  metadata as the first subrect-sampling path. Renderer material binding now
  also injects a `gTexture` -> `gTextureUvTransform` style push-constant
  convention, with `textured_quad`, `simple_color`, and the built-in
  post-processing shaders as the first shader consumers. PBR/runtime overlay
  coverage or backend texture views are still needed before the transient pool
  can safely reuse oversized sampled textures broadly.
- RenderGraph execution now emits lifecycle entry/exit barriers, and the RHI
  command-buffer contract has a typed backbuffer barrier path. The renderer
  maps backbuffer Present <-> ColorAttachment graph barriers to that path,
  Vulkan consumes those barriers instead of hidden swapchain begin/end layout
  transitions, Metal validates them as explicit no-op layout barriers, and
  direct public backbuffer pass helpers emit fallback barriers outside
  RenderGraph execution. Window/swapchain conformance and visual smoke still
  need to verify this path against real presentation.

These gaps should become testable TODOs, not reasons to delay the suite.

## Harness shape

The first offscreen executable test target exists:

```text
leisure_rhi_conformance_tests
```

Command-line shape:

```sh
leisure_rhi_conformance_tests \
  --backend vulkan \
  --artifact-dir build/test_artifacts/rhi_conformance/vulkan
```

When multiple backends are compiled, CTest should register one test per backend:

```text
leisure_rhi_conformance_vulkan
leisure_rhi_conformance_metal
```

Each run should write:

- `summary.json`: backend, status, elapsed time, messages, and artifact paths
  for passed/skipped/failed test cases.
- `*.bmp`: optional actual/expected readback images for render-target
  failures.
- `*.backend.log`: per-case engine/RHI backend logs emitted through
  `LOG_*`/spdlog during the test case.
- `*.log`: per-case failure/skip messages and artifact references when a case
  fails or skips.

The harness should use ordinary RHI interfaces first. Backend-native escape
hatches are allowed only inside a clearly named conformance helper while the
public RHI contract is being filled in.

## Capability model

Feature-heavy tests should query `IRHIDevice::GetCapabilities()` before
deciding whether to run or skip a case. The first capability snapshot includes:

- `supports_compute`
- `supports_texture_readback`
- `supports_buffer_readback`
- `supports_depth_sampling`
- `supports_mrt`
- `supports_timestamp_queries`
- `supports_secondary_command_buffers`
- `supports_descriptor_indexing`
- `supports_bindless_resources`
- `supports_swapchain_capture`
- `supports_compressed_texture_family_bc`
- `supports_compressed_texture_family_etc2`
- `supports_compressed_texture_family_astc`
- `max_color_attachments`
- `max_texture_dimension_2d`
- `max_storage_buffer_range`
- `min_storage_buffer_offset_alignment`
- `GetTextureFormatFeatures(format)` for per-format sampled/attachment/
  storage/transfer/filter/blit support
- `ChooseSupportedTextureFormat(...)` for backend-neutral format fallback
  selection

Tests should skip only from this capability data, not by backend name checks
inside test bodies.

## Phase 1: minimal offscreen contract

These are the first tests to implement because they protect resource upload,
offscreen render, and readback behavior without requiring a window.

### Device and capabilities

- Create the requested backend device.
- Verify `GetBackend()` and `GetDeviceName()`.
- Verify required baseline formats:
  `R8G8B8A8_UNORM`, `R8G8B8A8_SRGB`, `R16G16B16A16_SFLOAT`,
  and `D32_SFLOAT`.
- Verify capabilities are internally consistent.

### Buffer upload/readback

- Create a storage or transfer-capable buffer.
- Upload a known byte pattern with `UpdateData`.
- Read it back through a backend-neutral readback helper.
- Verify exact bytes, including a non-zero offset update.

Required API work:

- Done: add `IRHIBuffer::ReadData()` and `IRenderer::ReadBuffer()`.
- Done: define the first synchronization/readback contract for GPU-written
  buffers through `ComputeMemoryBarrier`, queue submission, fence wait, and
  buffer readback.
- Done: migrate the compute descriptor setup from raw descriptor-set handles
  to the typed bind group API.

### Texture upload/readback

- Create a small `R8G8B8A8_UNORM` texture with a checker pattern.
- Read back the texture.
- Verify dimensions, format, row order, and exact RGBA bytes.

Required API work:

- Done: add `IRHITexture::ReadData()` for textures created with
  `RHITextureUsage::TransferSrc`.
- Done: define row pitch behavior through the `row_bytes` argument; `0`
  requests tightly packed rows.
- Still needed for render-target or GPU-written textures: define
  synchronization/fence ownership and staging behavior.

### Render target clear/readback

- Create an offscreen color texture with color attachment and transfer/readback
  capability.
- Clear it to a known color using normal command buffer paths.
- Read it back and compare within exact or one-LSB tolerance.

Required API work:

- Avoid native swapchain image/view parameters in the ordinary path.
- Make texture state transitions explicit enough for tests to inspect failure.

## Phase 2: pipeline and sampling contract

### Texture sample to render target

- Upload a 2x2 texture with distinct colors.
- Render a fullscreen triangle/quad sampling it.
- Read back a small render target and verify sampled colors.

### Depth render

- Render two overlapping triangles at different depths.
- Verify depth test/write behavior through color output or depth readback.
- Done as a first foundation: clear a `D32_SFLOAT` depth attachment through
  the typed depth-only rendering path and read the depth texture back.
- Done: draw overlapping near/far triangles and verify both color output and
  depth readback at the target center.

### MRT

- Render one draw writing different colors to two color attachments.
- Read back both attachments.
- Skip if `max_color_attachments < 2`.
- Done as a first foundation: clear two color attachments through the typed
  multi-attachment texture-rendering path and read both back.
- Done: shader-written distinct outputs prove fragment output location mapping
  and pipeline color attachment layout for two color attachments.

### Descriptor/bind group basics

- Bind a sampled texture and uniform/storage buffer through the backend-neutral
  descriptor path.
- Verify shader-visible data affects render output.

This phase should drive the migration from raw descriptor sets toward
`BindGroupLayout`/`BindGroup`.

## Phase 3: compute and synchronization

### Compute buffer write

- Dispatch a compute shader that writes a known pattern to a storage buffer.
- Issue the required memory barrier.
- Read back the buffer.
- Done: `ComputeWriteBufferAndReadback` writes a deterministic `uint` pattern
  to a storage buffer and verifies CPU readback after a fence wait.

### Compute-to-graphics dependency

- Compute writes a buffer or texture.
- Graphics samples/reads it in the same submitted command sequence.
- Read back final color output.

Skip if `supports_compute` is false.

## Phase 4: swapchain/screenshot compatibility

These tests may require a window or platform surface and should be a separate
CTest label from offscreen conformance.

- Create swapchain.
- Render a known clear color.
- Capture image through `IRHISwapchain::CaptureImage`.
- Save/compare using `tools/screenshot_diff.py`.
- Keep no-window self-test/dry-run coverage for the command and summary
  artifact contract so the opt-in display lane does not rot between runs.

This overlaps with example smoke but uses minimal RHI scenes and should be
backend-contract focused.

## CTest labels

Use labels so CI can choose the right lane:

- `rhi_conformance_offscreen`: no window required.
- `rhi_conformance_window`: window/surface required.
- `rhi_conformance_slow`: optional larger cases.
- `rhi_conformance_backend_<name>`: backend-specific selection.

## Pass/fail policy

- Failure: required feature exists in capabilities but behavior does not match.
- Skip: feature is absent in capabilities or backend is not compiled.
- Error: harness cannot initialize, shader cannot compile, artifact cannot be
  written, or test setup is invalid.

Each skip must include a reason in `summary.json`.

## First implementation slice

1. Done: add `RHIBackendCapabilities` and `IRHIDevice::GetCapabilities()`,
   with Vulkan/Metal implementations plus a small interface-level unit test.
2. Done: add backend-neutral buffer readback through `IRHIBuffer::ReadData()`
   and `IRenderer::ReadBuffer()`, with Vulkan/Metal roundtrip coverage in
   `leisure_rhi_buffer_readback_tests`.
3. Done: add backend-neutral texture readback through
   `IRHITexture::ReadData()`, with Vulkan/Metal upload/readback coverage in
   `leisure_rhi_texture_readback_tests`.
4. Done: add backend-neutral render-target clear/readback validation.
5. Done: add `leisure_rhi_conformance_tests` with:
   - device/capabilities test;
   - buffer upload/readback test;
   - texture upload/readback test;
   - render-target clear/readback test.
6. Done: register the target with the `rhi_conformance_offscreen` CTest label.

## Next implementation slice

1. Add `summary.json`, optional BMP artifacts, and backend log output for
   conformance failures.
   - Done: `summary.json` records schema, totals, per-test backend/status,
     elapsed time, backend log message counts, skip/failure messages, and
     artifact paths.
   - Done: failed/skipped cases write per-case `.log` artifacts.
   - Done: render-target mismatches write actual/expected BMP artifacts.
   - Done: per-case backend log streams are written as `.backend.log`
     artifacts and referenced by `summary.json`.
2. Done: split CTest entries per compiled backend:
   `leisure_rhi_conformance_vulkan` and `leisure_rhi_conformance_metal`, with
   `rhi_conformance_backend_<name>` labels and per-backend artifact dirs.
3. Done: separate Vulkan headless/offscreen instance setup from GLFW surface
   extension discovery through `RHIDeviceConfig::enable_presentation = false`,
   so Vulkan conformance can initialize without a window.
4. Done: add GPU-written buffer synchronization/readback coverage through a
   compute shader case.
5. Done: add basic MRT clear/readback coverage through typed texture
   rendering.
6. Done: add basic depth clear/readback coverage through typed depth-only
   rendering.
7. Done: add geometry depth test/write coverage with overlapping draws.
8. Done: add shader-written distinct MRT output coverage.
9. Start migrating conformance cases away from native `void*` rendering
   parameters as typed RHI attachment APIs land.
   - Done first slice: conformance pipeline binding uses
     `BindPipeline(IRHIPipeline*)` instead of native pipeline handles.
   - Done second slice: renderer pipeline binding uses
     `BindPipeline(IRHIPipeline*)` instead of native pipeline handles.
10. Start migrating descriptor-heavy conformance cases away from raw descriptor
    set handles as typed bind-group APIs land.
    - Done first slice, superseded by bind groups: descriptor binding used
      `BindDescriptorSet(IRHIPipeline*, void*)` instead of explicit native
      pipeline layout handles.
    - Done second slice: `IRHIBindGroup`, typed descriptor-pool write helpers,
      and `BindBindGroup(IRHIPipeline*, IRHIBindGroup*)` remove raw descriptor
      set handles from the conformance compute case and renderer material
      binding.
    - Done third slice: `AllocateBindGroup(IRHIPipeline*, set)` hides
      pipeline-owned native descriptor set layout access from ordinary
      conformance and renderer allocation call sites.
    - Done fourth slice: `IRHIBindGroupLayout` and
      `CreateRHIBindGroupLayout` introduce the formal typed layout object, and
      the conformance compute case allocates its storage-buffer bind group from
      that layout.
    - Done fifth slice: `IRHIBindGroupPool` and
      `CreateRHIBindGroupPool` move ordinary renderer and conformance
      allocation/write/free code off the legacy `IRHIDescriptorPool` name.
    - Done sixth slice: `PushConstants(IRHIPipeline*, ...)` removes ordinary
      renderer compute, fullscreen, and draw push-constant paths from direct
      native pipeline layout access.
    - Done seventh slice: the transitional
      `BindDescriptorSet(IRHIPipeline*, void*)` public overload was removed;
      ordinary code now uses `BindBindGroup`.
    - Done eighth slice: `BeginSwapchainRendering` and
      `EndSwapchainRendering` remove ordinary renderer backbuffer begin/end
      paths from direct native swapchain image, image-view, and depth
      attachment access.
    - Done ninth slice: `SetSwapchainDepthAttachment` removes the core
      `Engine` command-recording setup from direct swapchain depth image/view
      access.
    - Done tenth slice: remove the raw public command-buffer
      `BindDescriptorSet(void*, void*)` path; ordinary binding now has to go
      through `BindBindGroup`.
    - Done eleventh slice: remove the unused legacy public
      `CreateRHIDescriptorSetLayout` and `CreateRHIDescriptorPool` factory
      entry points.
    - Done twelfth slice: remove the public `IRHIDescriptorSetLayout`
      compatibility interface and `AllocateDescriptorSet(layout)` raw
      allocation overload.
    - Done thirteenth slice: rename the public binding description type and
      `RHIPipelineDesc` field to bind-group terminology
      (`RHIBindGroupLayoutBinding` and `bind_group_bindings`).
    - Done fourteenth slice: move raw descriptor allocation/write/free methods
      behind backend-private hooks and overrides.
    - Done fifteenth slice: remove the raw public command-buffer
      `BindPipeline(void*, ...)` path; ordinary pipeline binding now has to go
      through `BindPipeline(IRHIPipeline*)`.
    - Done sixteenth slice: remove the raw public command-buffer
      `PushConstants(void*, ...)` path; ordinary push constants now have to go
      through `PushConstants(IRHIPipeline*, ...)`.
    - Done seventeenth slice: remove raw public command-buffer rendering
      helpers (`BeginRendering`, `EndRendering`, `ClearImageView`, and
      `SetDepthAttachment`) and keep them as backend internals.
    - Done eighteenth slice: remove public pipeline native descriptor-set
      layout accessors; backend bind-group allocation now uses backend-private
      pipeline layout access.
    - Done nineteenth slice: remove public `GetNativePipelineLayout`;
      backend command-buffer code now uses backend-private pipeline layout
      access.
    - Done twentieth slice: replace public `IRHIPipeline::GetNativeHandle`
      with `IRHIPipeline::IsValid`; backend command buffers use
      backend-private native pipeline access.
    - Done twenty-first slice: replace public `IRHIBuffer::GetNativeHandle`
      with `IRHIBuffer::IsValid`; backend descriptor writes use
      backend-private native buffer access.
    - Done twenty-second slice: replace public `IRHISampler::GetNativeHandle`
      with `IRHISampler::IsValid`; Vulkan descriptor, IBL, and ImGui paths use
      backend-private native sampler access.
    - Done twenty-third slice: replace public `IRHIShader::GetNativeHandle`
      with `IRHIShader::IsValid`; Vulkan pipeline creation uses
      backend-private native shader module access.
    - Done twenty-fourth slice: replace public
      `IRHIBindGroupLayout::GetNativeHandle` with
      `IRHIBindGroupLayout::IsValid`; backend pools own native layout access.
    - Done twenty-fifth slice: remove public `IRHIBindGroup::GetNativeHandle`
      and `ReleaseNativeHandle`; Vulkan/Metal bind-group allocations now live
      behind backend-private bind-group wrapper types.
    - Done twenty-sixth slice: remove public
      `IRHITexture::GetNativeImage`, `GetNativeImageView`, and
      `GetNativeLayerView`; backend texture native access now stays inside
      Vulkan/Metal implementation files.
    - Done twenty-seventh slice: remove public swapchain color/depth native
      image accessors; backend command-buffer and UI paths use
      backend-private swapchain access.
    - Done twenty-eighth slice: remove public `IRHIDevice` native interop
      accessors; Vulkan/Metal backend files now use backend-private device
      accessors.
    - Done twenty-ninth slice: remove the unused public `IRHIDescriptorPool`
      compatibility type, rename renderer reset terminology to
      `ResetBindGroupPool`, and rename Vulkan/Metal backend RHI pool/layout
      classes to bind-group terminology.
    - Done thirtieth slice: decouple public `RHITextureFormat` enum values
      from Vulkan `VkFormat` numbers, add backend-private Vulkan conversion
      helpers, update KTX2 `vkFormat` import to explicit mapping, and add
      `leisure_rhi_texture_format_tests`.
    - Done thirty-first slice: decouple public `rhi_constants::Format`
      constants from Vulkan `VkFormat` numbers while keeping backend
      attachment/vertex format switches explicit.
    - Done thirty-second slice: replace the remaining public pipeline/vertex
      `uint32_t` format fields in `RHIVertexAttribute`, `RHIPipelineDesc`,
      and renderer `GraphicsPipelineDesc` with the typed `RHIFormat` enum.
    - Done thirty-third slice: add `RHIShaderArtifact` with source path,
      compiled path, target, entry point, defines, and optional in-memory
      target data; route renderer and conformance shader creation through it;
      make Metal consume explicit source/entry instead of inferring source
      from `.spv` paths or fixed `main`.
    - Done thirty-fourth slice: add `GetTextureFormatFeatures` and
      `ChooseSupportedTextureFormat`, implement Vulkan/Metal format feature
      masks, cover helper behavior in `leisure_rhi_capabilities_tests`, and
      cover sampled/depth/transfer/fallback expectations in conformance.
    - Done thirty-fifth slice: route ordinary 8-bit ResourceManager texture
      upload and embedded glTF 8-bit texture import format choice through
      format features, falling back from sRGB to UNORM sampled uploads when
      needed, and add `leisure_resource_manager_tests` coverage.
    - Done thirty-sixth slice: tighten ResourceManager texture import format
      selection to require sampled+transfer-dst upload support, including
      ordinary 8-bit textures, embedded glTF images, and KTX2 transcode/final
      format checks.
    - Done thirty-seventh slice: add HDR/EXR floating-point upload fallback
      from RGBA32F to RGBA16F sampled+transfer-dst with CPU half-float
      conversion and `leisure_resource_manager_tests` coverage.
    - Done thirty-eighth slice: add `ChooseRenderTextureFormat`, route
      Renderer render texture create/resize through descriptor-implied
      format features, and cover sampled/unsampled, linear/nearest,
      color fallback, and depth failure semantics in
      `leisure_render_texture_tests`.
    - Done thirty-ninth slice: add a Renderer shader reflection cache keyed by
      backend/source/entry/file stamp, reuse cached Slang layouts across
      repeated `ReflectShaderLayout` calls, and cover repeated reflection plus
      missing entry failure in `leisure_shader_reflection_tests`.
    - Done fortieth slice: add `WindowNativeHandle`, route Vulkan/Metal
      swapchain creation and ImGui backend initialization through typed window
      handle validation, keep `GetNativeWindow()` as a compatibility wrapper,
      and cover handle validity semantics in
      `leisure_window_native_handle_tests`.
    - Done forty-first slice: add `RHINativeSurface`, route `Engine`
      swapchain initialization through `WindowNativeHandle` to
      `RHINativeSurface` mapping, update Vulkan/Metal swapchain initialization
      signatures, remove the backend swapchain dependency on `IWindow*`, and
      extend `leisure_window_native_handle_tests` with RHI native surface
      validity semantics.
    - Done forty-second slice: add typed `ChooseKTX2TranscodeTarget` and
      `ChooseKTX2UploadFormat` helpers, route KTX2 load through sampled+
      transfer-dst checked transcode/upload selection, allow KTX2 sRGB formats
      to fall back to matching UNORM upload formats, and cover target
      selection plus fallback/unsupported semantics in
      `leisure_resource_manager_tests`.
    - Done forty-third slice: add shared `ToPipelineAttachmentFormat`, use
      actual post-processing scene-color and deferred G-buffer texture formats
      when creating initial fullscreen/geometry pipelines, and cover the
      texture-format-to-pipeline-format mapping in
      `leisure_render_texture_tests`.
    - Done forty-fourth slice: add `permutation_key` and `enable_debug_info`
      metadata to `RHIShaderArtifact`, add stable
      `BuildRHIShaderArtifactCacheKey` handling sorted defines and in-memory
      artifact hashes, store the key on renderer shader resources, and cover
      define-order/permutation/debug/content key semantics in
      `leisure_shader_reflection_tests`.
    - Done forty-fifth slice: add `ShaderCompiler` disk artifact cache path
      and freshness helpers, reuse current cached artifacts when explicit
      compile output paths are up to date, route Metal runtime MSL compilation
      through the `RHIShaderArtifact` cache key, and cover cache path/freshness
      semantics in `leisure_shader_reflection_tests`.
    - Done forty-sixth slice: add `ShaderCompileOptions`, route shader
      defines/debug-info into deterministic Slang compile argument generation,
      pass `RHIShaderArtifact` defines/debug settings into Metal runtime MSL
      compilation, and cover argument construction in
      `leisure_shader_reflection_tests`.
    - Done forty-seventh slice: add an artifact-descriptor overload for
      `ShaderCompiler::BuildArtifactCachePath`, route Metal IBL baker MSL and
      legacy Vulkan shader module SPIR-V compilation through stable
      `RHIShaderArtifact` cache paths, and cover artifact-path construction in
      `leisure_shader_reflection_tests`.
    - Done forty-eighth slice: recursively collect quoted shader includes for
      artifact freshness checks, reject stale cache hits when included shader
      sources are newer or missing, and cover transitive include freshness in
      `leisure_shader_reflection_tests`.
    - Done forty-ninth slice: add `ShaderArtifactCacheCleanupOptions` and
      cleanup result reporting, expose `BuildArtifactCacheDirectory`, trim
      cached artifacts by age and total byte budget, run cleanup once when
      persistent artifact cache paths are used, and cover cleanup behavior in
      `leisure_shader_reflection_tests`.
    - Done fiftieth slice: expose `RenderGraphCompileResult` with ordered
      passes and resource first/last-use spans, route execution through that
      compiled result, and cover texture/backbuffer lifetime inspection in
      `leisure_render_graph_tests`.
    - Done fifty-first slice: add `RenderGraphResourceTransition` records for
      cross-pass write/read hazards, avoid read-only transitions, and cover
      write->read, read->write, and backbuffer write->write transitions in
      `leisure_render_graph_tests`.
    - Done fifty-second slice: add `RenderGraphResourceState` and
      `RenderGraphResourceBarrier` records, map compiled transitions into
      backend-neutral state pairs, and cover color/read/present state mappings
      in `leisure_render_graph_tests`.
    - Done fifty-third slice: add `RenderGraphTextureHandle`,
      transient texture descriptors via `RenderGraph::CreateTexture`,
      imported texture metadata via `RenderGraph::ImportTexture`, imported
      texture-use inspection, transient texture read/write declarations, and
      clear/reset coverage in `leisure_render_graph_tests`.
    - Done fifty-fourth slice: add `RenderGraphLoadOp`,
      `RenderGraphStoreOp`, clear values, `RenderGraphAttachmentOps`, compiled
      attachment-use inspection, and tests covering color/depth/backbuffer
      load-store-clear declarations.
    - Done fifty-fifth slice: add `RenderGraphBufferHandle`,
      `RenderGraphBufferDesc`, transient/imported buffer descriptor inspection,
      buffer read/write declarations, buffer lifetime/transition/barrier state
      inspection, and clear/reset coverage in `leisure_render_graph_tests`.
    - Done fifty-sixth slice: add per-resource initial/final state inspection
      to `RenderGraphResourceLifetime` and cover texture, buffer, and
      backbuffer state spans in `leisure_render_graph_tests`.
    - Done fifty-seventh slice: add `RenderGraphCompileResult::DebugDump`
      covering passes, resources, lifetimes, transitions, barriers, and
      attachment ops, with smoke coverage in `leisure_render_graph_tests`.
    - Done fifty-eighth slice: add `RenderGraphCompiledBarrierPlan` with
      resource state ranges and pass barriers, populate it from compiled
      lifetimes/barriers, include it in debug dumps, and cover texture/buffer
      plan entries in `leisure_render_graph_tests`.
    - Done fifty-ninth slice: add per-pass RenderGraph barrier batches,
      include them in debug dumps, route `RenderGraph::Execute` through an
      optional barrier emission hook before the target pass, and cover emitted
      order/failure behavior in `leisure_render_graph_tests`.
    - Done sixtieth slice: add backend-neutral
      `IRHICommandBuffer::ResourceBarrier` texture/buffer barriers, implement
      them for Vulkan and Metal, wire renderer RenderGraph barrier batches into
      the RHI path for imported renderer textures/buffers, and cover
      texture-state plus buffer barrier acceptance in
      `leisure_rhi_conformance_tests`.
    - Done sixty-first slice: add `RenderGraphCompiledAliasingPlan` with
      transient allocation slots and per-resource allocation mappings, alias
      compatible non-overlapping transient texture/buffer lifetimes, include
      the plan in debug dumps, and cover alias/non-alias cases in
      `leisure_render_graph_tests`.
    - Done sixty-second slice: change backbuffer writes to compile as
      ColorAttachment pass uses while preserving Present external initial/final
      state, add entry/exit barriers to `RenderGraphCompiledBarrierPlan`, dump
      those sections, and cover backbuffer Present<->ColorAttachment state
      boundaries in `leisure_render_graph_tests`.
    - Done sixty-third slice: add backend-neutral `RHIAttachmentOps` with
      load/store/clear values, implement explicit attachment ops for Vulkan and
      Metal swapchain/texture rendering, route renderer clear/load paths
      through the explicit contract, and cover explicit clear plus load-store
      preservation in `leisure_rhi_conformance_tests`.
    - Done sixty-fourth slice: expose compiled RenderGraph attachment ops to
      execute callbacks through `RenderGraphContext`, route scene/MRT/
      fullscreen pass descriptors through those ops into renderer pass setup,
      make engine/editor/example graph passes declare clear/load/dont-care
      behavior explicitly, and cover current-pass attachment-op lookup in
      `leisure_render_graph_tests`.
    - Done sixty-fifth slice: add explicit depth-only `RHIAttachmentOps`
      overloads to Vulkan and Metal RHI command buffers, introduce renderer
      `DepthRenderPassDesc`, route cascaded/local shadow graph passes through
      compiled depth attachment ops, and cover depth clear plus load-store
      preservation in `leisure_rhi_conformance_tests`.
    - Done sixty-sixth slice: allocate RenderGraph transient texture/buffer
      allocation slots through renderer frame-slot resources, expose
      `RenderGraphContext::ResolveTexture/ResolveBuffer` for transient handles,
      remap transient barrier batches to actual renderer handles before RHI
      barrier emission, and cover aliasing plus resolved barrier resources in
      `leisure_render_graph_tests`.
    - Done sixty-seventh slice: replace one-frame transient teardown with a
      fence-safe renderer transient resource pool, return frame transient
      resources to free lists after their frame slot is released, reuse
      matching texture/buffer descriptors by handle, keep allocation-failure
      discard paths explicit, and verify the existing transient resolve/
      barrier tests still pass in `leisure_render_graph_tests`.
    - Done sixty-eighth slice: emit RenderGraph lifecycle entry/exit barriers
      during execution, add `RHIBackbufferBarrier` to the command-buffer
      `ResourceBarrier` contract, route renderer Backbuffer barriers through
      that typed path, remove Vulkan swapchain begin/end hidden present/color
      layout transitions, preserve direct public backbuffer pass helpers with
      fallback barriers, validate Metal backbuffer barriers as explicit
      no-ops, and cover backbuffer entry/exit emission in
      `leisure_render_graph_tests`.
    - Done sixty-ninth slice: add a first fixed budget/eviction policy to the
      renderer RenderGraph transient free pool, estimate texture/buffer pool
      bytes, tag returned resources with a release serial, reuse matching
      descriptors while debiting free-pool bytes, and prune idle or
      over-budget free resources after fence-safe frame-slot release.
    - Done seventieth slice: add first RenderGraph profiling-label metadata,
      let pass setup override the label while defaulting to the pass name,
      carry the label through compile results, debug dumps, and execute
      contexts, and cover compile/debug/context behavior in
      `leisure_render_graph_tests`.
    - Done seventy-first slice: record CPU-side RenderGraph pass profile
      samples around each pass execution, include pass name, profiling label,
      compiled order, original pass index, and elapsed CPU milliseconds, route
      renderer samples into `PerformanceStats`, write them to example
      `--perf-report` JSON artifacts, and cover success/failure sampling in
      `leisure_render_graph_tests`.
    - Done seventy-second slice: expose
      `RenderGraphTransientPoolPolicy` and
      `RenderGraphTransientPoolTelemetry` on `IRenderer`, replace the fixed
      transient free-pool budgets with configurable texture/buffer budgets and
      max-idle-release policy, count transient allocations/reuses/evictions
      plus free/in-flight bytes, write transient pool telemetry to example
      `--perf-report` JSON artifacts, and cover the policy/telemetry contract
      in `leisure_renderer_transient_pool_tests`.
    - Done seventy-third slice: add backend-neutral
      `IRHICommandBuffer::BeginDebugLabel/EndDebugLabel`, wrap RenderGraph
      pass execution in profiling-label debug scopes, emit Vulkan
      `VK_EXT_debug_utils` command-buffer labels when available, keep Metal as
      a successful no-op marker contract for now, and cover successful and
      failing pass label balancing in `leisure_render_graph_tests`.
    - Done seventy-fourth slice: add the first backend-neutral timestamp
      query contract through `IRHITimestampQueryPool`,
      `IRHIDevice::CreateTimestampQueryPool`, and command-buffer
      reset/write-timestamp hooks, implement Vulkan timestamp query pools with
      tick-period reporting and readback, keep unsupported backends on the
      default null/false path behind `supports_timestamp_queries`, and cover
      Vulkan monotonic timestamp readback in `leisure_rhi_conformance_tests`.
    - Done seventy-fifth slice: wire timestamp queries into RenderGraph pass
      execution, record begin/end query indices per pass, let the renderer
      prepare per-frame-slot query pools and collect results after the frame
      slot fence, publish GPU pass timings through `PerformanceStats` and
      example `--perf-report` JSON artifacts, and cover success/failure
      timestamp ordering in `leisure_render_graph_tests`.
    - Done seventy-sixth slice: add a bounded oversized reuse policy for
      RenderGraph transient buffers, keep transient textures on exact
      descriptor matching to preserve attachment-size semantics, expose the
      new policy and oversized-reuse counter through transient pool telemetry
      and example perf reports, and cover the matching rules in
      `leisure_renderer_transient_pool_tests`.
    - Done seventy-seventh slice: add schema versioning to example
      `--perf-report` artifacts, make the fixed-frame smoke runner validate
      required draw-count, CPU/GPU RenderGraph timing, and transient-pool
      telemetry fields after each real example run, and cover the schema guard
      in the no-window runner self-test.
    - Done seventy-eighth slice: add a default-off display-enabled fixed-frame
      example smoke CTest lane with `example_smoke_display` and
      `rhi_conformance_window` labels, configurable example selection and
      optional baseline enforcement, plus no-window smoke labels for the
      existing script self-tests and dry-run checks.
    - Done seventy-ninth slice: add reviewed display-baseline manifest
      support to the fixed-frame smoke runner, update manifests when accepting
      baselines, validate screenshot file name, size, and SHA-256 before
      diffing when a manifest is present, and allow CI to require reviewed
      manifest entries for display smoke baselines.
    - Done eightieth slice: add an optional display-smoke screenshot
      variation guard that inspects captured BMP pixels before baseline
      update/diff, fails uniform clear-color captures for geometry-present
      smoke scenes, records variation stats in runner summaries, covers the
      guard in the no-window self-test, and exposes it through
      `LEISURE_REQUIRE_DISPLAY_SMOKE_SCREENSHOT_VARIATION`.
    - Done eighty-first slice: add an offline shader artifact manifest for
      checked-in SPIR-V files, a generator/validator tool with self-tests,
      stricter `compile_shaders.sh` failure handling plus automatic manifest
      write/validate, and no-window CTest coverage for stale, missing, or
      orphaned shader artifacts.
    - Done eighty-second slice: tighten KTX2 BasisU transcode target
      selection so the RGBA32 fallback is reported as supported only when the
      final R8G8B8A8 linear and sRGB upload formats are sampled+transfer-dst
      capable, fail early with a clear ResourceManager diagnostic when no
      transcode target can be uploaded, and cover supported/unsupported RGBA32
      fallback semantics in `leisure_resource_manager_tests`.
    - Done eighty-third slice: add backend-neutral
      `RHITextureFormatName` and texture-format feature flag string helpers,
      route ResourceManager texture/glTF/HDR/KTX2 upload failure diagnostics
      and fallback logs through readable format/feature names, and cover both
      helper output plus real unsupported texture-load diagnostics in
      `leisure_rhi_capabilities_tests` and `leisure_resource_manager_tests`.
    - Done eighty-fourth slice: add an explicit opt-in oversized transient
      texture reuse policy with waste-pixel bounds, keep default texture reuse
      on exact descriptor matching, expose the new policy and oversized reuse
      counter through transient-pool telemetry and perf-report schema version
      2, and cover exact/default plus bounded oversized matching in
      `leisure_renderer_transient_pool_tests`.
    - Done eighty-fifth slice: separate renderer logical render-texture
      extents from physical RHI allocation extents, refresh the logical
      descriptor when a transient texture reuses an oversized allocation, use
      logical extents for `GetTextureInfo` and texture render-pass setup, and
      keep sampled oversized reuse rejected until texture-view/subrect
      semantics exist. `leisure_renderer_transient_pool_tests` covers the
      extent resolver and sampled-reuse guard.
    - Done eighty-sixth slice: bump example perf-report schema to version 3,
      add a `render_graph_profile_summary` object with CPU/GPU pass counts,
      total pass time, max pass time, and GPU timing availability, and make the
      smoke runner schema guard require those summary fields.
    - Done eighty-seventh slice: add a no-window display-smoke command
      contract guard. `example_smoke_runner.py --validate-command-contract`
      checks generated fixed-frame commands for screenshot capture,
      exit-after-screenshot, perf-report output, and expected artifact paths;
      CTest now registers `leisure_example_smoke_runner_display_dry_run` with
      `example_smoke_no_window` and `rhi_conformance_window_config` labels so
      presentation-smoke wiring is guarded before a display-enabled job runs.
    - Done eighty-eighth slice: write per-backend RHI capability artifacts
      from `DeviceAndCapabilitiesAreConsistent`. Each artifact records backend
      and device identity, `RHIBackendCapabilities`, and readable feature names
      for every public `RHITextureFormat`; the conformance summary references
      these artifacts so backend differences are visible in CI output.
    - Done eighty-ninth slice: make transient texture reuse decisions
      explainable and expose sampled oversized texture reuse rejections through
      renderer transient-pool telemetry and example perf-report schema version
      5. This keeps the current sampled-subrect safety guard while making the
      future texture-view/subrect optimization target measurable.
    - Done ninetieth slice: add `tools/rhi_conformance_summary_check.py` with
      a self-test and CTest integration. The checker validates
      `summary.json` totals, requires backend capability artifacts for passed
      device/capability cases, and checks each capability artifact's schema,
      backend/device identity fields, `RHIBackendCapabilities`, complete
      public texture-format feature list, referenced artifact existence,
      skipped/failed `case_log` artifacts, and backend-log count/artifact
      consistency.
    - Done ninety-first slice: add `leisure_rhi_window_conformance`, a minimal
      window/swapchain conformance harness. The default no-window lane runs
      `--self-test` and `--dry-run` under `rhi_conformance_window_config`,
      writes a `leisure.rhi_window_conformance.summary.v1` summary artifact,
      and keeps the real presentation path opt-in through
      `LEISURE_ENABLE_RHI_WINDOW_CONFORMANCE=ON`, where it creates a small
      window, initializes a presentation-enabled RHI device and typed native
      surface swapchain, acquires an image, clears through typed backbuffer
      barriers, captures when supported, and presents.
    - Done ninety-second slice: add
      `tools/rhi_window_conformance_summary_check.py` with self-test and CTest
      integration. The checker validates summary schema/mode/counts, backend
      result uniqueness, dry-run `planned` results, positive window/swapchain
      fields for passed real-window results, and capture metadata
      consistency. The dry-run summary check is fixture-ordered after
      `leisure_rhi_window_conformance_dry_run`; the opt-in display lane also
      registers a summary check that requires all backends to pass.
    - Done ninety-third slice: add the first texture sampling subrect metadata
      contract. `TextureSamplingRegion` is exposed through `TextureInfo` and
      `TextureBindingInfo`, renderer binding/info queries populate logical
      extent, physical extent, UV scale, and subrect flags, transient-pool unit
      tests cover the resolver, and Vulkan/Metal ToolUI images consume the UV
      scale/offset so preview paths can show logical subrects of oversized
      physical allocations.
    - Done ninety-fourth slice: add the first material/shader consumer for
      texture sampling subrects. Renderer material binding now derives
      `*UvTransform` push constants from each bound texture's
      `TextureSamplingRegion`, `textured_quad` samples through
      `gTextureUvTransform`, transient-pool unit tests cover transform value
      ordering and naming, and refreshed SPIR-V artifacts keep the offline
      shader manifest valid. Sampled oversized texture reuse remains guarded
      off until more shader paths or backend texture views consume the same
      metadata.
    - Done ninety-fifth slice: broaden texture sampling subrect consumers to
      ordinary material and built-in post-processing paths. `simple_color`
      now samples albedo through `gAlbedoMapUvTransform`, bloom extract/blur/
      composite, vignette, tone mapping, and the custom chromatic example
      sample `gSource`/`gBloom` through matching UV transforms, and the shader
      artifact manifest has been refreshed after recompiling SPIR-V. PBR and
      runtime overlay remain follow-up paths because they need a push-constant
      budget or backend texture-view decision before enabling sampled
      oversized transient texture reuse broadly.
    - Done ninety-sixth slice: add backend-neutral graphics secondary command
      buffers, ordered offscreen conformance coverage, capability artifacts,
      and D3D12/Vulkan/Metal native mappings.
    - Done ninety-seventh slice: add backend-neutral GPU memory snapshots and
      a conformance consistency case for device budgets and allocator details.
    - Next: apply format fallback to remaining import edge cases, add
      PBR/runtime overlay or backend texture-view consumption for sampled
      transient texture subrects before enabling sampled oversized reuse, add
      actual reviewed display-smoke baseline artifacts, run the opt-in
      window/swapchain conformance lane on display-capable CI, extend shader
      artifact policy to Metal/D3D12 targets and reflection metadata, and
      continue the platform surface creation split from typed window/surface
      interop.

This sequence gives the engine a real portability contract while keeping the
initial blast radius small.
