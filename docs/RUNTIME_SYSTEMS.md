# Animation, physics and performance

[Leisure Engine](../Readme.md) · [Animation](#animation) · [Physics](#physics) · [Instanced Rendering](#instanced-rendering) · [Performance Statistics](#performance-statistics)

## Animation

The animation layer is declared in `<leisure/animation/animation.h>`:

- `PropertyAnimator` owns callback-backed keyframe tracks for application and engine properties.
- `SkeletalAnimator` evaluates format-neutral model translation, rotation, and scale channels, including step, linear, and cubic-spline interpolation. `SetPlaybackRange` can isolate one action inside a baked timeline; `SetLoopBlendDuration` smoothly closes a non-seamless range in either playback direction, and persistent node modifiers can suppress root translation or unwanted joint rotation without altering the source asset.
- `GPUSkinningPalette` owns one joint-matrix storage buffer per frame in flight and binds it to `gJointMatrices`. Remove the bindings before cleanup or replacement. The renderer retains retired buffers until the frame-slot fences complete.

`ResourceManager::LoadModel` imports node hierarchies, mesh instances, joints, weights, inverse bind matrices, skins, and animation clips from glTF/GLB/FBX. The built-in PBR and Blinn-Phong vertex shaders apply up to four joint influences when a skinning palette is bound.

`animation_demo` shows a procedural cube driven by CPU property tracks beside an animated glTF fox driven by `SkeletalAnimator` and `GPUSkinningPalette`. Its `ToolUI` panel controls playback, speed, clip selection, seeking, material mode, and camera azimuth.

## Physics

The public physics API is declared in `<leisure/physics/physics_world.h>`.
Application code works with `PhysicsWorld`, `PhysicsBodyDesc`,
`PhysicsShape`, and `PhysicsCharacterController`; Jolt types remain private
under `engine/src/physics/backend/jolt/`.

Enable physics through `EngineConfig`:

```cpp
leisure::EngineConfig config;
config.enable_physics = true;

leisure::Engine engine;
engine.Initialize(config);

auto* physics = engine.GetPhysicsWorld();
leisure::PhysicsBodyDesc body;
body.shape = leisure::PhysicsShape::Sphere(0.5f);
body.transform.position = {0.0f, 5.0f, 0.0f};
physics->CreateBody(body, scene_node);
```

## Instanced Rendering

`InstanceData` contains an instance transform and color. Create one or more
instance buffers through `IRenderer`, then attach the active buffer to a scene
node:

```cpp
std::vector<leisure::InstanceData> instances(400);
auto buffer = renderer->CreateInstanceBuffer(instances);
node->SetInstanceBuffer(buffer, static_cast<uint32_t>(instances.size()));
```

Dynamic examples use one instance buffer per frame in flight before calling
`UpdateInstanceBuffer`.

Ordinary non-blended scene draws can also be batched automatically when their
resolved pipeline, mesh, submesh, material, and complete parameter blocks are
equal and the vertex layout exposes `gInstanceData`. Buffer parameters are
compared by handle, offset, and range: shared frame/shadow buffers can batch,
while distinct skinning palettes and other per-object buffers remain separate.

## Performance Statistics

Enable the shared performance module and overlay with:

```cpp
leisure::EngineConfig config;
config.enable_performance_stats = true;
```

This automatically enables the `ToolUI` backend and displays FPS, smoothed
frame time, CPU frame time, executed draw calls, rendered triangles, OS process
memory, engine-tracked allocations, and backend GPU memory usage/budget.
Renderer statistics include additional views, instance counts, and shadow
passes. The latest values are available through
`Engine::GetPerformanceStats()`.

All windowed examples enable this overlay. The `events` example is
console-only, so it does not create a `ToolUI` frame.

For platform-event investigations, set
`config.platform_event_diagnostic_threshold_ms = 50.0` to log completed calls
at or above 50 ms. The default disables the new logs; the shared examples opt
in only when `--perf-report` is supplied. Performance snapshots separately
retain window-update and presentation-change intervals. Existing CPU frame
time starts after platform events and must not be used to rule out a stall in
that earlier phase. See [platform event diagnostics](PLATFORM_EVENT_DIAGNOSTICS.md)
for timestamps, costs, hidden-window behavior, and attribution limits.
