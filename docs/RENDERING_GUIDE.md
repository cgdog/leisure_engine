# Rendering and compute

[Leisure Engine](../Readme.md) · [Compute Pipelines](#compute-pipelines) · [Render Textures And RenderGraph](#render-textures-and-rendergraph) · [Post Processing](#post-processing) · [Cascaded Directional Shadows](#cascaded-directional-shadows)

## Compute Pipelines

Compute shaders use the same Slang reflection and `MaterialParameters` shader
parameter bag as graphics shaders:

```cpp
auto pipeline = render_assets->LoadComputePipeline(shader_path);
auto buffer = renderer->CreateBuffer(
    byte_size, leisure::RHIBufferUsage::Storage, initial_data);

leisure::MaterialParameters parameters;
parameters.SetBuffer("gValues", buffer);
parameters.SetFloat("multiplier", 2.0f);

renderer->DispatchCompute(
    command_buffer, pipeline, group_count_x, 1, 1, parameters);
```

Prefer adding compute work as a pass from `Application::OnRenderGraph` or
`ApplicationCallbacks::on_render_graph`. The RenderGraph declaration is the
only application pre-render path; raw command-buffer callbacks are not part of
the lifecycle API. The renderer inserts its compute memory barrier after
dispatch so following GPU work can consume shader writes.

## Render Textures And RenderGraph

Render textures are created by the renderer and return an ordinary
`TextureHandle`:

```cpp
leisure::RenderTextureDesc desc;
desc.width = 1024;
desc.height = 1024;
desc.format = leisure::RHITextureFormat::R16G16B16A16_SFLOAT;
auto color = renderer->CreateRenderTexture(desc);

leisure::Material material;
material.SetTexture("gTexture", color);
```

Applications add custom passes with `Application::OnRenderGraph` or the small
application callback adapter. Each pass declares texture reads and
color/depth/backbuffer writes, then records work through the
backend-independent renderer:

```cpp
leisure::ApplicationCallbacks application;
application.on_render_graph =
    [&](leisure::RenderGraph& graph,
        const leisure::RenderFrameData&) {
        graph.AddPass(
            "Offscreen",
            [&](leisure::RenderGraphPassBuilder& builder) {
                builder.WriteColor(color);
                builder.WriteDepth(depth);
            },
            [&](const leisure::RenderGraphContext& context) {
                leisure::SceneRenderPassDesc pass;
                pass.color_target = color;
                pass.depth_target = depth;
                pass.SetViewProjection(
                    view_projection, camera_position, time);
                return renderer->RenderScenePass(
                    context.command_buffer,
                    context.image_index, pass);
            });
    };
engine.Run(application);
```

The graph performs stable dependency sorting from declared hazards. Use
`SceneRenderPassDesc::SetViewProjection` or `SetRenderView` when a custom scene
pass needs a camera override. Resource aliasing and asynchronous queues are
intentionally not part of this initial implementation.

## Post Processing

Initialize `PostProcessing` with the renderer; built-in shaders resolve through
the engine resource mount. Keep it alive until rendering stops:

```cpp
leisure::PostProcessing post;
post.Initialize(renderer);
post.Bloom().intensity = 1.0f;
post.Bloom().resolution_scale = 0.5f;  // Optional half-resolution bloom.
post.Vignette().enabled = true;
post.ToneMapping().operator_type =
    leisure::ToneMappingOperator::Aces;
```

The scene and every pre-tone-mapping effect render into linear
`R16G16B16A16_SFLOAT` textures. The built-in order is bloom, custom effects,
vignette, then tone mapping/presentation. Custom fragment shaders receive the
previous stage as `gSource`. Bloom ping-pong targets can render at a lower
resolution through `BloomSettings::resolution_scale`; this keeps the scene and
final composite full resolution while reducing blur-pass cost. Call
`post.Cleanup()` before destroying the renderer.

## Cascaded Directional Shadows

`leisure::CascadedShadowMap` owns a depth texture array, one uniform buffer per frame in flight, and the depth-only shadow pipeline. A typical frame performs:

1. Update directional light, scene transforms, and any camera movement in
   `Application::OnUpdate`, `Scene::CreateUpdateScript(...)`, or scene-node
   scripts.
   Ordinary single-camera scenes can rely on `Scene::SetActiveCamera` for
   aspect-ratio and render-view submission.
2. Call `CascadedShadowMap::Update`.
3. Apply shadow resources to scene materials with `ApplyToMaterial(Material*)`.
4. Call `CascadedShadowMap::AddRenderGraphPasses` from
   `Application::OnRenderGraph`.

Initialize it with the engine's frame count:

```cpp
leisure::CascadedShadowMap shadows;
shadows.Initialize(
    engine.GetDevice(),
    engine.GetRenderer(),
    depth_shader_path,
    {},
    engine.GetFramesInFlight());
```

Call `shadows.Cleanup()` before the engine and renderer are destroyed.

Scene meshes cast directional shadows by default. Use
`MeshRenderer::SetCastsShadow(false)` or
`SetSubmeshCastsShadow(slot, false)` for glass, water, particles, highlights,
and other geometry that should not enter depth passes. The CSM renderer filters
these draws and automatically instances compatible shadow casters. Opaque
casters use the geometry-only depth path; `MaterialAlphaMode::Mask` casters use
the material's base-color alpha and packed cutoff in dedicated regular or
instanced alpha-tested CSM pipelines. Each cascade rejects caster bounds outside
its light-space volume by default. Set
`CascadedShadowConfig::enable_caster_culling` to `false` for capture or A/B
diagnostics. Draws with frustum culling explicitly disabled remain conservative
and are submitted to every active cascade.
