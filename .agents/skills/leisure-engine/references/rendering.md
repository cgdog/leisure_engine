# Rendering

## Renderer and frame data

- `IRenderer` exposes handle-based meshes, textures, shaders, materials, pipelines, buffers, graphics/compute dispatch, scene/depth/fullscreen recording, and statistics.
- Scene submission becomes immutable `RenderFrameData`. Render-thread mode uses snapshot/queue ownership; consult ADR 0002 and threading tests before altering it.
- Supported paths include forward, Forward+ local-light culling, deferred geometry/lighting, instancing, transparency, custom meshes, and multiple viewports.

## RenderGraph and textures

- Declare passes and explicit versioned texture/buffer reads/writes with subresources, access/state, attachment load/store ops, imports, transients, exports, and present.
- Compiler/executor provide dependency ordering, diagnostics, barriers, transient lifetime/aliasing plans, profiling, and GPU timestamps. Follow ADR 0003 resource-state contracts.
- Create renderer-owned render textures through `CreateRenderTexture`; sample them through normal material texture bindings.
- Post processing builds HDR graph chains with fullscreen/custom effects, bloom, vignette, temporal history, tone mapping, and final presentation.

## Lighting and effects

- Directional cascaded shadows can be Engine-managed or added explicitly with `CascadedShadowMap`.
- `LocalShadowMap` supports point, spot, and area-light validation paths.
- `GPUParticleSystem` uses compute simulation and indirect/instanced rendering through RenderGraph.
- Runtime paths cover alpha blending/transparency, PBR refraction/scattering, skyboxes/IBL, deferred materials, and compute pipelines.

## RHI

- Public RHI contracts cover device, swapchain, command buffers, buffers, textures/samplers, shaders, pipelines, descriptors/bind groups, sync, vertex layouts, constants, and environment baking.
- Construct backends only through `rhi_factory`. Vulkan is complete; Metal and D3D12 remain factory placeholders unless current code proves otherwise.
- Follow ADR 0004 and run RHI conformance tests for contract changes.

## Primary examples

Use `render_texture`, `post_processing`, `directional_shadow`, `forward_plus_lights`, `deferred_rendering`, `instancing`, `particles`, `transparency`, `split_screen`, and `multithreaded_rendering`.
