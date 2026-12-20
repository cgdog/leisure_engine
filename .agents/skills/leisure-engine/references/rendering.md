# Rendering

## Browser WebGPU

- The RHI constructor table in `rhi_factory.cpp` selects private implementations. The WebGPU backend owns the single graphics queue, primary encoders, logical frame slots and completion serials. Only advertise implemented capabilities. WebGPU currently has no secondary buffers, timestamp pool, hardware wireframe mode or memory budget. `primitives` demonstrates a line-list fallback.
- WebGPU uses group 0 for reflected resources and group 1 for dynamic uniform data. Each command buffer packs aligned constants into reusable upload pages. Bind groups are immutable snapshots, rebuilt after writes. Keep usage transitions in RenderGraph and track mip/layer state even when the native API handles synchronization.
- Canvas resources use UNORM plus a compatible sRGB view and expire at the frame boundary. Encode capture copies before present. Depth-only read passes omit load/store operations. Texture resize retains usage and subresource layout and retires the old allocation through frame slots.

## Gaussian splatting

- Forward supports `GaussianSplatComponent` / `RenderFrameData::gaussians` through a private `GaussianSplatRenderer`: GPU projection/SH0–3, stable global per-view radix sort, instanced ellipse raster. Shared input assets and frame-slot graph scratch stay separate; no runtime readbacks. Default order is opaque → Gaussian → ordinary transparency → post. Original opaque refraction snapshots exclude Gaussian; subsequent composited snapshots include it.
- Radix scatter uses per-bin 256-lane bitmasks plus prefix popcounts for stable local ranks, independent of hardware wave width; all lanes participate in both group barriers, including a partial tail. Raster passes projected center/conic/color/alpha limits as flat vertex varyings instead of reading a storage record per fragment. It still uses back-to-front quads without tile opacity early termination; high-resolution overdraw remains a cost.
- `IRenderer::AddGaussianSplatPasses` accepts explicit HDR/depth graph outputs and real target width/height for RT/custom pipelines. Use its returned color version. Default Forward invokes it automatically; Deferred does not yet integrate it. Only translation/rotation/positive uniform instance scale is supported.
- `RenderGraphPassBuilder::ReadDepthAttachment` consumes the existing version with Load/Store and DepthRead. The command buffer must use `depth_read_only=true`, with a depth-nonwriting PSO. D3D12 uses read-only DSV and DEPTH_READ/SRV; Vulkan uses read-only attachment layout; Metal retains Load/Store and no depth write. Native tests currently cover Windows D3D12/Vulkan; Metal is pending.
- `EngineLinear` decodes SH color before HDR blending. `ReferenceEncoded` wraps the Gaussian composite with encode/decode passes for training-image comparisons. Main opaque depth remains unchanged: depth effects, exact mesh intersections, relighting, shadows and transparent per-Gaussian interleaving are unsupported. See `docs/3DGS_IMPLEMENTATION_ZH.md` and the Bonsai example before extending this path.

## Renderer and frame data

- `IRenderer::GetDeviceName()` reports the actual active RHI adapter name for
  game performance reports; record it together with the backend and the tested
  output/quality settings rather than inferring the adapter from host hardware.

- `IRenderer` exposes handle-based meshes, textures, shaders, materials, pipelines, buffers, graphics/compute dispatch, scene/depth/fullscreen recording, and statistics. The concrete `Renderer` header is private at `engine/src/render/renderer_impl.h`; products and RHI backends must not include it, while focused implementation tests need an explicit private include path. Persistent renderer identities are strongly typed `RendererHandle<Tag>` values backed by per-resource generational allocators; never replace them with integral aliases or manufacture live handles from an index. Use `ToPacked`/`FromPacked` only at diagnostic or serialization boundaries. `InstanceBufferHandle` intentionally shares `BufferHandle` because both resolve through the same registry, while RenderGraph-local handles remain a separate SSA identity domain. Loaded assets enter the renderer through ownership-transferring `AdoptTexture`; `RegisterBorrowedTexture` is reserved for helpers such as shadow maps and overlay upload resources whose enclosing owner has an explicit longer lifetime. Destroy a borrowed handle before its external RHI objects. Follow ADR 0007 and ADR 0009 when changing handle representation, implementation visibility, or backend dependency direction.
- Scene submission becomes immutable `RenderFrameData`. Each `DrawCall` stores only draw-scoped state such as its computed `model_matrix`, mesh/submesh, material, instances, and visibility/shadow flags; it does not duplicate camera, light, fog, or time state. View- and scene-scoped built-ins come from the active `RenderFrameData`/render view and are owned and uploaded by the renderer. Render-thread mode uses snapshot/queue ownership; consult ADR 0002 and threading tests before altering it.
- Supported paths include forward, Forward+ local-light culling, deferred geometry/lighting, instancing, transparency, custom meshes, and multiple viewports.
- The canonical cross-backend coordinate, clip-space, viewport, UV, cubemap-face, skybox, shadow, and render-texture contract is documented in `docs/RENDERING_COORDINATE_CONVENTIONS.md`. Keep shared shader math canonical and isolate native viewport adaptation in each RHI backend; do not add unexplained backend-specific flips.
- Defaults added while conforming a Material to a Shader schema are non-lossy and should not emit migration warnings. Warn when authored values are removed or reset because of a type mismatch.
- CPU auto-instancing is conservative: compatible draws must share the same Material resource and sparse draw overrides as well as pipeline, mesh, and submesh. Material buffers are allowed only when the complete parameter blocks match exactly, including buffer handle, offset, and range; this lets scenery sharing frame/shadow buffers batch while distinct skin palettes remain separate. The selected vertex pipeline must expose `gInstanceData`. It runs independently of `RenderThreadingConfig::enabled` and can be explicitly controlled through `IRenderer::SetAutomaticInstancingEnabled`; never use a threading toggle to change instancing or submitted-draw semantics. Compatible batches for a pass are packed into one transient `InstanceData` buffer and bind byte ranges through `DrawCall::instance_buffer_offset`; each batch start is padded to the element multiple required by `RHIBackendCapabilities::min_storage_buffer_offset_alignment`, while the elements inside a batch remain tightly packed for shader indexing. Do not regress to one transient allocation per batch. The `multithreaded_rendering` benchmark disables it for both phases so every visible object remains an independent submitted draw.
- Automatic-instancing candidate maps are operation-local scratch state. Clear
  their keys between batching operations because material hashes can contain
  frame-varying shadow or skinning parameters; retaining historical keys causes
  linear CPU-time and memory growth even when draw counts remain constant.
- Multithreaded rendering worker-partitions immutable draw visibility preparation and native graphics recording. The calling thread resolves pipelines, allocates/writes bind groups, uploads automatic-instance data, and builds immutable prepared draw packets; workers only consume those packets and record backend commands. Secondary eligibility uses the prior completed frame's maximum post-instancing draw count, so heavily instanced scenes with only a few submitted draws stay inline. `RenderThreadingStats` separates visibility, automatic instancing, command preparation, command recording, wait, and secondary-list counts. `worker_wait_time_ms` is included within visibility `prepare_cpu_time_ms`. See `docs/PARALLEL_COMMAND_RECORDING_DESIGN.md` and use the controlled `multithreaded_rendering --benchmark-ab` path for comparisons.

## RenderGraph and textures

- `IRenderer::RetireBuffer` immediately invalidates a buffer handle while retaining
  the native storage until every previously used frame slot completes after that
  retirement. Use it for immutable input-buffer replacement between frames without
  `WaitIdle`; stop referring to the old handle first, including in unexecuted
  RenderGraphs. Already submitted descriptors remain valid. A renderer with no
  previously used slots releases immediately; `ResetBindGroupPool` advances the
  retirement queue only after the Engine's slot fence succeeds, and GPU idle or
  cleanup drains it. `DestroyBuffer` retains immediate-release semantics for
  callers that already prove lifetime safety. This contract is backend-neutral
  and follows the renderer's single-owner resource mutation rules.
  `RetireTexture` applies the same fence-based retirement to renderer-owned
  textures and samplers; borrowed objects retain their external-owner requirement.
  `PostProcessHistoryRegistry` uses texture retirement when descriptions change,
  so resizing temporal history does not destroy resources referenced by queued GPU
  frames. Effects can use `PostProcessEffectBuildContext::graph` together with
  `history` and `add_fullscreen_pass_to` to acquire, render directly into, and
  schedule commits for a persistent history write view. Imported attachment views
  resolve their own attachment operations; ordinary `add_fullscreen_pass` still
  allocates a transient output. Both fullscreen services retain raw storage reads.

- Declare passes and explicit versioned texture/buffer reads/writes with subresources, access/state, attachment load/store ops, imports, transients, exports, and present.
- Compiler/executor provide dependency ordering, diagnostics, barriers, transient lifetime/aliasing plans, profiling, and GPU timestamps. Follow ADR 0003 resource-state contracts.
- Frame-slot transient resources return to the renderer pool after the slot
  fence completes. Budget/age pruning runs after the next graph reacquires its
  working set; do not prune between slot release and graph allocation, because
  that recreates attachments every frame when the working set exceeds budget.
- Create renderer-owned render textures through `CreateRenderTexture`; sample them through normal material texture bindings.
- Default forward Scene RenderGraph passes declare sampled textures from resolved renderer-owned Materials plus per-draw overrides. Keep this dependency collection in sync with material resolution so a produced render texture is not culled merely because its binding lives on a Material handle.
- Post processing builds HDR graph chains with fullscreen/custom effects, bloom, depth-aware Depth of Field, vignette, temporal history, tone mapping, and final presentation. `DepthOfFieldSettings` exposes focus distance/range, aperture strength, and maximum blur radius. An HDR effect that must operate on immersed transparent content but before a later interface layer can use `PostProcessPlacement::BeforeTransparentPriority`; the forward renderer merges active effect boundaries with draw priorities, runs the full-resolution effect on the current color/depth before that priority, and excludes it from the ordinary after-scene chain. Keep such effects in the `HDR` domain and preserve the SSA depth/color dependencies across the following attachment `Load` writes.
- Deferred lighting writes linear HDR color to an explicit `R16G16B16A16_SFLOAT` attachment. Tone-map only in the post-processing present pass, which dithers before sRGB quantization, and keep vertex/fragment varying semantics identical for Metal validation.
- Metal Slang reflection uses the `ConstantBuffer` category for native buffer slots, including read-only and writable storage buffers; use `ShaderResource` for texture slots. Preserve descriptor identity by type as well as set/binding; equal numeric texture and buffer slots must not overwrite or deduplicate one another.
- Metal command recording and `CAMetalLayer::nextDrawable` require bounded autorelease pools. Drain command-buffer recording temporaries at `End` so multiple command buffers can be recorded on one thread without overlapping pools; retain submitted command buffers and drawables through their explicit ownership paths.

## Lighting and effects

- Cold-disabled directional shadows bind a cleared 1x1 D32 array and an immutable zero-cascade uniform for receivers. Call `Engine::SetCascadedShadowsEnabled` to allocate the full atlas on first enable. Warm disable stops caster passes and retains frame-safe receiver bindings. A material providing both a custom shadow uniform and its own depth array keeps that pair on the cold-disabled path.
- Directional cascaded shadows can be Engine-managed or added explicitly with
  `CascadedShadowMap`. `MeshRenderer::SetCastsShadow` and
  `SetSubmeshCastsShadow` propagate immutable per-draw caster state. The
  engine-managed depth pass filters non-casters, partitions opaque from
  `MaterialAlphaMode::Mask` casters, and may auto-instance compatible
  mesh/submesh transforms. Opaque geometry uses the material-independent depth
  pipeline; masked geometry retains material/texture state and uses dedicated
  regular or instanced alpha-tested CSM stages so cutout silhouettes match the
  forward pass. Per-cascade light-space caster culling is enabled by default
  through `CascadedShadowConfig::enable_caster_culling`; draws that explicitly
  disable frustum culling stay conservative and enter every active cascade.
- `LocalShadowMap` supports point, spot, and area-light validation paths and
  accepts the same optional ordinary/instanced/masked shader set as CSM. Pass
  all four auxiliary depth shaders when alpha-tested local-light silhouettes
  or automatic shadow instancing are required; omitting them preserves the
  legacy ordinary-depth fallback.
- `GPUParticleSystem` uses compute simulation and fixed-capacity instanced rendering through RenderGraph. The current RHI exposes direct `Draw`/`DrawIndexed` and `Dispatch`, not indirect command methods; an `Indirect` buffer usage flag alone does not provide indirect rendering. Particle state and instance outputs are GPU-only storage/UAV buffers initialized at creation; do not create writable outputs through CPU-upload instance-buffer helpers.
- Runtime paths cover alpha blending/transparency, PBR refraction/scattering, skyboxes/IBL, deferred materials, and compute pipelines.
- The PBR refraction example demonstrates screen-space scene-color refraction,
  not cubemap transmission. Game-owned Shaders declare `scene_color` and, when
  opaque geometry must bound the ray, `scene_depth` frame inputs. Forward
  rendering then splits after opaque rendering: `gSceneColor` samples the
  opaque color copy, while `gSceneDepth` samples a separate `R32_SFLOAT` depth
  snapshot. A Shader that instead declares `composited_scene_color` samples a
  transient copy of all lower `Material::transparent_priority` layers; lower
  priorities render first and each equal-priority group remains stably
  far-to-near. Because both color semantics deliberately reuse `gSceneColor`,
  Renderer rejects a priority containing both declarations. Transparent draws
  continue using the original depth texture as a writable depth attachment,
  avoiding the illegal read/write alias. Renderer-
  owned projection-depth terms can reconstruct opaque view distance without
  growing the 256-byte object push block. IBL cubemaps remain reflection/ambient
  inputs only; never key this behavior off a Shader display name. The snapshot
  depth is still one opaque layer, not depth peeling.
- PBR refraction projects a world-space refracted-ray endpoint through the active view-projection matrix to derive its scene-color UV. Keep world-space directions out of direct UV arithmetic; doing so causes camera-dependent and rotation-periodic distortion artifacts. The example material helper culls back faces because this is a single-entry-surface composite; rendering both sides with depth writes disabled causes triangle-order folds on closed meshes.
- SSA transient attachment `Load` writes consume the immediately preceding texture version. Preserve that predecessor dependency when extending RenderGraph versioning or attachment validation.
- Deferred debug gizmos use the GBuffer material alpha as an unlit marker so local-light intensities do not turn visualization lines into bloom sources.

## RHI

- Public RHI contracts cover device/queues, swapchain, command buffers, buffers,
  textures/samplers, shaders, pipelines, descriptors/bind groups, timeline sync,
  vertex layouts, transient shader data, and environment baking.
- RenderGraph profiling labels are also native GPU-capture regions. D3D12 maps
  balanced `BeginDebugLabel`/`EndDebugLabel` calls to command-list
  `BeginEvent`/`EndEvent` and refuses to close an unbalanced list. Vulkan
  requests `VK_EXT_debug_utils` opportunistically even when validation layers
  are disabled, emits command-buffer labels when the extension is available,
  and keeps the API as a successful no-op when it is not. Metal currently keeps
  the same successful no-op contract; native Metal capture markers remain a
  known backend gap.
- `BeginRHITextureUpload` copies every described subresource into backend-owned
  staging before returning and exposes a pollable `IRHITextureUpload`. `Poll`
  must never wait for queue/device idle, and `TakeTexture` succeeds only after
  completion. Vulkan owns a per-ticket command pool, command buffer, staging
  allocation, and fence until completion. D3D12/Metal/WebGPU currently use an
  immediate-completion fallback. Do not publish or sample an in-flight texture.
- `RHICommandBufferLevel::Secondary` is a graphics-only, non-submittable recording level executed inside a primary pass begun with `SecondaryCommandBuffers` contents. Secondary begin requires primary ownership plus color/depth/sample inheritance. D3D12 maps this to bundles (with viewport/scissor replayed by the primary), Vulkan to secondary command buffers with command-buffer-owned pools, and Metal to parallel child render encoders. Barriers, attachment begin/end, compute, timestamps, and queue submission remain primary-only.
- `IRHIDevice::GetMemorySnapshot` reports backend-neutral GPU usage and budget, plus allocator block/allocation bytes and counts when `allocator_details_available` is true. D3D12 uses D3D12MA segment budgets, Vulkan uses VMA device-local heap budgets, and Metal exposes device current allocation/recommended working-set telemetry without claiming allocator-detail counters.
- `RHIBackendCapabilities::min_storage_buffer_offset_alignment` is the byte alignment required when a storage-buffer descriptor binds a nonzero offset. Resource packers must honor it without leaking backend checks into scene or material code; a value of one means the backend reports no stricter descriptor-offset constraint.
- Submit command buffers through `IRHICommandQueue` with monotonic
  `RHIFencePoint` waits/signals. Swapchain acquire returns a move-only
  `RHIAcquiredImage`; pass its opaque present token through submission and
  consume it with presentation. Binary semaphores and queue-family indices are
  backend-private. Vulkan enables timeline-semaphore device features for RHI
  fences and keys render-finished binary semaphores by swapchain image so they
  are not reused while a presentation wait may still own them.
- Use the single `RHIFormat` namespace, explicit vertex semantics, per-color
  attachment pipeline descriptions, `RHIBufferDesc` memory classes, and precise
  buffer/texture states. Do not recreate backend-shaped convenience overloads.
- `SetTransientShaderData` describes per-draw/dispatch bytes, not a guaranteed
  native push/root-constant mechanism. Each backend chooses its safe transient
  storage implementation.
- Vulkan currently maps reflected transient shader data to native push
  constants. Pipeline creation validates the reflected byte size against the
  selected device's `maxPushConstantsSize`; keep built-in shader layouts within
  that limit and treat an oversized custom layout as a pipeline-creation error.
  The cross-backend built-in PBR contract is exactly 256 bytes; its alpha mode
  and cutoff share the final packed word. Fresh SPIR-V compilation and shader
  reflection tests must accompany layout changes because stale adjacent
  artifacts can otherwise hide an oversized source layout.
- Combined sampled-texture reflection carries separate texture and sampler
  bindings. DXIL `t#` and `s#` namespaces can differ; never derive a D3D12
  sampler register from the texture binding. D3D12 sampler descriptors are
  cached globally within the bind-group pool rather than copied per draw.
- D3D12 transient bind groups share a shader-visible descriptor heap across
  in-flight frame slots. Descriptor free ranges remain sorted and coalesce
  only with affected neighbours; avoid whole-list sorting/coalescing per freed
  group because dynamic batches otherwise cause progressive CPU-frame decay.
- DXIL reflection must preserve unordered-access bindings as writable storage buffers. Transient shader data owns `b0`, so ordinary reflected constant buffers use explicit nonzero registers; keep the shader reflection tests covering UAV mutability and CBV separation when editing built-in shaders.
- KTX2/Basis uploads use top-left 2D UV orientation and the canonical cubemap layer order `+X, -X, +Y, -Y, +Z, -Z`. Noncanonical compressed KTX orientation is rejected because block-compressed payloads cannot be flipped safely without decode/re-encode; do not compensate with backend shader flips.
- Native HDR-to-cubemap, irradiance, prefilter, and BRDF-LUT bake triangles must interpolate `v=0` at the framebuffer top. D3D12/Metal positive-height viewports put NDC `+Y` there, while the Vulkan native IBL bake's positive-height viewport puts NDC `-Y` there; backend vertex UVs may differ only to preserve identical top-left-oriented outputs.
- `RHITextureOptimizedClearValue` is an optional resource-creation performance
  hint. It never implies a render-pass clear; attachment load/clear behavior
  remains explicit in command/RenderGraph attachment ops.
- Presentation consumes canonical linear renderer output through an sRGB swapchain attachment on every backend. D3D12 flip-model resources remain `B8G8R8A8_UNORM` but use a compatible `B8G8R8A8_UNORM_SRGB` RTV and report the sRGB RHI format; Vulkan selects an sRGB surface format rather than silently falling back to UNORM. Captures represent the encoded presented image. Quantize display-referred RGB using an sRGB attachment between tone mapping and downstream passes. Samples decode to linear RGB, and alpha remains linear. Scale tone-map dither by the inverse local sRGB slope to keep its peak-to-peak amplitude near one encoded code throughout the shadows and highlights. An intermediate linear 8-bit attachment discards shadow levels before the final sRGB conversion.
- `SwapchainConfig::transparent` is the active committed alpha-presentation mode, not native framebuffer capability. `IRHISwapchain::Reconfigure` changes extent and that active mode as one safe-boundary transaction. On Windows/D3D12 an alpha-capable GLFW window retains its existing `CreateSwapChainForComposition`/`DXGI_ALPHA_MODE_PREMULTIPLIED` chain and logical off/on commits without a risky HWND/DComp replacement. An alpha-capable Windows/Vulkan window is created with `WS_EX_NOREDIRECTIONBITMAP`; its OPAQUE WSI swapchain is attached to a hidden surrogate HWND, then each completed frame is read back and published to the main HWND through a premultiplied DirectComposition surface. Keep that bridge active for both logical modes because the main HWND redirection policy is creation-time state; opaque frames carry alpha 1. The native WSI present remains necessary to release acquired images but must never target the main HWND or it will cover the composition visual with an opaque client. Windows bridge setup requires OPAQUE composite alpha plus TRANSFER_SRC support and fails closed if either the surrogate WSI or DirectComposition path cannot be established. Other Vulkan hosts still require exact OPAQUE while disabled and exact PRE_MULTIPLIED while enabled. A failed native recreation must leave the prior mode valid or mark the swapchain invalid so Engine terminates rather than fake-committing. Standard transparent blending already produces premultiplied RGB plus coverage alpha. A final compositor-boundary pass applies output opacity equally to RGB/alpha and enforces `RGB<=alpha`, eliminating bloom/dither RGB at alpha zero without multiplying translucent edges by alpha twice.
- On Windows/Vulkan, `WindowsAlphaReadbackQueue` keeps two mapped staging buffers and fences. Ordinary frames pick the newest completed copy. If the next staging slot is busy or still has unseen pixels, retain the copy and present the hidden native image on its render semaphore. An ordinary frame has at most one pending CPU upload on the serial compositor worker. A new image may replace that pending image. The first frame after creation or reconfiguration, the first visible or resumed frame and a synchronous screenshot must publish the current copy. A GPU-staged screenshot does not require synchronous composition. Gate slot reuse with its fence, and retain the per-image semaphore contract. Preserve the transfer-write to host-read barrier and invalidate noncoherent memory before copying pixels. Queue-idle belongs to teardown, outside the steady-state path.
- Reset Vulkan timestamp queries on the command buffer before writing them. The public timestamp path also works on devices without optional host query reset. When profiling transparent presentation, record wall-clock frame percentiles alongside GPU render time on the same adapter, scene, resolution and frame limit.
- `RHIQueueClockSample` optionally pairs the graphics queue device counter with the native host monotonic counter. Use that queue's timestamp period and valid bit width. D3D12 supplies QPC. Windows Vulkan opts into `VK_EXT_calibrated_timestamps` only when tracing requests it and the selected device exposes it. Keep unsupported backends on raw timing. Frame markers are recorded before ordinary scene commands and after staged captures. Query slots can be reused only after that generation's graphics fence completes.
- `EngineConfig::presentation_policy` and `SwapchainConfig::presentation_policy` express product goals through `PresentationPolicy`: `Synchronized` maps to Vulkan FIFO, D3D12 interval one, and Metal display sync; `LowLatencyNoTearing` prefers Vulkan Mailbox, uses D3D12 flip-model interval zero without the tearing flag, and falls back to display-synchronized Metal; `UncappedAllowTearing` prefers Vulkan Immediate then Mailbox/FIFO, uses D3D12 interval zero with tearing when supported, and disables Metal display sync. `EngineConfig::frame_rate_limit` is an independent CPU limiter. Never compare backend FPS with different presentation policies or frame limits.
- Translate engine-owned flags and enums, including `ShaderStage`, explicitly
  in every backend; numeric compatibility with Vulkan, Metal, or another native
  API is never part of the RHI contract.
- Construct backends only through `rhi_factory`. Vulkan, Metal, and D3D12
  implement the hardened contract. Ordinary builds compile every backend
  supported by the target platform, and `EngineConfig::graphics_backend`
  selects one when an Engine instance starts.
- `EngineConfig::graphics_backend` defaults to D3D12 on Windows, Metal on
  macOS, Vulkan on Linux and WebGPU on Emscripten.
- `EngineConfig::graphics_adapter_preference` and `RHIDeviceConfig::adapter_preference`
  share `kDefaultRHIAdapterPreference` (`HighPerformance`). Prefer a compatible
  discrete GPU. Explicit `Default` restores platform selection and `MinimumPower`
  prefers low-power hardware. D3D12 and Vulkan index compatible adapters in
  preference order. Metal uses the requested power class with system fallback.
  WebGPU forwards a hint to the browser. Metal and WebGPU expose the selected
  adapter at index 0 only. Fail invalid indices. Shared examples honor explicit
  `--gpu-preference` and `--gpu-index` overrides.
- The D3D12 backend keeps private types in responsibility-specific headers,
  collected by `../../../../engine/src/rhi/backend/d3d12/d3d12_rhi_internal.h`,
  with common types in `../../../../engine/src/rhi/backend/d3d12/d3d12_rhi_shared.h`.
  Device, sync, buffer, texture, command-buffer, pipeline, descriptor, and IBL
  work live in focused implementation files. Keep backend factory glue in
  `../../../../engine/src/rhi/backend/d3d12/d3d12_rhi_backend.cpp`; do not move
  these native types into public RHI headers.
- Follow ADR 0004 and run RHI conformance tests for contract changes.
- For D3D12 changes, follow `docs/D3D12_RHI_INTEGRATION_PLAN.md`; it records the
  implemented design, validation evidence, remaining cross-platform gates, and
  acceptance matrix.

## Primary examples

`PostProcessing::AddFullscreenPass` declares storage-buffer reads for persistent
`MaterialInstance::SetBuffer` bindings as well as graph-owned inputs. Callers may
bind a persistent volume/metadata buffer without manually adding a duplicate
dependency; the pass preserves the binding's offset and range. Resource lifetime
remains the caller's responsibility until outstanding GPU work has completed.

Use `render_texture`, `post_processing`, `directional_shadow`, `forward_plus_lights`, `deferred_rendering`, `instancing`, `particles`, `transparency`, `split_screen`, and `multithreaded_rendering`.
- An offscreen still exposure replays the immutable single-view forward scene for every aperture point, including the camera layer mask, translucent priorities, depth snapshots and refractive boundaries. It averages RGBA16F before post processing. The live camera, display dithering, and existing preview depth-of-field remain independent. The capture supports a full-frame perspective view without Gaussian splats.
- Optional readback roots may use SetOptionalSideEffect. If initial transient allocation fails, the executor releases the provisional allocations, compiles without optional roots, then attempts the required frame once before recording any GPU commands. Errors after recording begins remain terminal for that frame. An optional readback must check that its producing pass actually recorded before publishing bytes.

## Recording a frame capture

- Use `IRHICommandBuffer::RecordImageReadback` after the last draw and before ending the original graphics commands. A displayed source must be the acquired image in Present state. A resolved exposure must be a transfer source. Preserve those layouts and retain the source through GPU completion. A successful recording owns a separate staging allocation. Only a successful submit supplies its fence value.
- Poll on the engine thread after the original timeline completes. Reject the device removal sentinel. Pass CPU-owned, top-left RGBA8 pixels to workers. A backend returning null selects same-frame synchronous readback. A failed recorded read must fail its ticket. See `docs/RENDERING_COORDINATE_CONVENTIONS.md` for backend details.
- Hidden and minimized ticks may poll completed copies without waiting, submitting more work or acquiring an image. In synchronous Vulkan fallback, check queue completion, map the allocation before invalidating it, and unmap on both success and invalidation failure.
