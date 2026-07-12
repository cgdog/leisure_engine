# Rendering

## Renderer and frame data

- `IRenderer` exposes handle-based meshes, textures, shaders, materials, pipelines, buffers, graphics/compute dispatch, scene/depth/fullscreen recording, and statistics.
- Scene submission becomes immutable `RenderFrameData`. Render-thread mode uses snapshot/queue ownership; consult ADR 0002 and threading tests before altering it.
- Supported paths include forward, Forward+ local-light culling, deferred geometry/lighting, instancing, transparency, custom meshes, and multiple viewports.

## RenderGraph and textures

- Declare passes and explicit versioned texture/buffer reads/writes with subresources, access/state, attachment load/store ops, imports, transients, exports, and present.
- Compiler/executor provide dependency ordering, diagnostics, barriers, transient lifetime/aliasing plans, profiling, and GPU timestamps. Follow ADR 0003 resource-state contracts.
- Create renderer-owned render textures through `CreateRenderTexture`; sample them through normal material texture bindings.
- Post processing builds HDR graph chains with fullscreen/custom effects, bloom, depth-aware Depth of Field, vignette, temporal history, tone mapping, and final presentation. `DepthOfFieldSettings` exposes focus distance/range, aperture strength, and maximum blur radius.
- Deferred lighting writes linear HDR color to an explicit `R16G16B16A16_SFLOAT` attachment. Tone-map only in the post-processing present pass, which dithers before sRGB quantization, and keep vertex/fragment varying semantics identical for Metal validation.
- Metal reflection uses separate native binding namespaces for textures and buffers. Preserve descriptor identity by type as well as set/binding; equal numeric texture and buffer slots must not overwrite or deduplicate one another.
- Metal command recording and `CAMetalLayer::nextDrawable` require bounded autorelease pools. Drain frame-temporary objects after command submission while retaining the submitted command buffer and drawable through their explicit ownership paths.

## Lighting and effects

- Directional cascaded shadows can be Engine-managed or added explicitly with `CascadedShadowMap`.
- `LocalShadowMap` supports point, spot, and area-light validation paths.
- `GPUParticleSystem` uses compute simulation and indirect/instanced rendering through RenderGraph.
- Runtime paths cover alpha blending/transparency, PBR refraction/scattering, skyboxes/IBL, deferred materials, and compute pipelines.
- Built-in PBR refraction is screen-space scene-color refraction, not cubemap transmission. Frames containing `Builtin/PBRRefraction` split forward rendering into opaque scene capture, scene-color copy, and transparent composition; `gSceneColor` samples the opaque snapshot while IBL cubemaps remain reflection/ambient inputs only.
- PBR refraction projects a world-space refracted-ray endpoint through the active view-projection matrix to derive its scene-color UV. Keep world-space directions out of direct UV arithmetic; doing so causes camera-dependent and rotation-periodic distortion artifacts. The built-in material culls back faces because this is a single-entry-surface composite; rendering both sides with depth writes disabled causes triangle-order folds on closed meshes.
- SSA transient attachment `Load` writes consume the immediately preceding texture version. Preserve that predecessor dependency when extending RenderGraph versioning or attachment validation.
- Deferred debug gizmos use the GBuffer material alpha as an unlit marker so local-light intensities do not turn visualization lines into bloom sources.

## RHI

- Public RHI contracts cover device, swapchain, command buffers, buffers, textures/samplers, shaders, pipelines, descriptors/bind groups, sync, vertex layouts, constants, and environment baking.
- Construct backends only through `rhi_factory`. Vulkan is complete; Metal and D3D12 remain factory placeholders unless current code proves otherwise.
- Follow ADR 0004 and run RHI conformance tests for contract changes.

## Primary examples

Use `render_texture`, `post_processing`, `directional_shadow`, `forward_plus_lights`, `deferred_rendering`, `instancing`, `particles`, `transparency`, `split_screen`, and `multithreaded_rendering`.
