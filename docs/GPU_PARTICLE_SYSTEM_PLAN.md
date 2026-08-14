# GPU Particle System Implementation Plan

## Goal

Replace the first CPU-simulated particle prototype with a GPU-only particle
system. CPU code owns configuration, renderer resources, dispatch scheduling,
and UI/example controls, but particle simulation state lives only in GPU storage
buffers and is updated by compute shaders.

## Scope For This Slice

- Add a public `leisure::GPUParticleSystem` API under `engine/include/leisure/render/`.
- Remove the CPU particle data model and CPU simulation path from the engine.
- Simulate particles in a compute shader using storage buffers.
- Render particles as instanced camera-facing billboards using the existing
  renderer `InstanceData` path.
- Keep the first implementation deterministic enough for examples by using
  shader-side hash random generation seeded by particle index, frame index, and
  user seed.
- Validate the feature through a `particles` example with ToolUI controls and
  the existing fixed-frame smoke options.

## Non-Goals

- No GPU append/consume freelist, indirect draw, GPU sorting, collision, or
  texture-atlas animation in this slice.
- No CPU readback for alive counts every frame.
- No CPU fallback particle system.

## Data Layout

The system owns persistent renderer buffers for particle data plus per-frame
parameter buffers:

- `gParticleStates`: one `ParticleState` per particle, read/write by compute.
- `gInstanceData`: one `InstanceData` per particle, written by compute and read
  by the billboard vertex shader.
- `gParticleParams`: one per frame in flight, uploaded by CPU with emitter,
  spawn, camera, timing, and reset parameters.

The instance buffer is deliberately the same layout already consumed by
`DrawCall::instance_buffer`:

```text
float4x4 transform
float4 color
```

Dead particles are rendered with zero alpha and a zero scale. This avoids CPU
readback and indirect draw work while keeping the existing draw path unchanged.

## Shader Flow

1. `gpu_particles_update.comp.slang`
   - For each particle index:
     - If alive, integrate age, velocity, acceleration, drag, position, and
       rotation.
     - If dead and spawning is requested, initialize a new particle from the
       current emitter settings.
     - Build a camera-facing billboard transform.
     - Write `InstanceData` for rendering.
2. `particle_billboard.vert.slang`
   - Reads `gInstanceData[SV_InstanceID]`.
   - Transforms the fixed quad mesh into world space.
3. `particle_billboard.frag.slang`
   - Applies optional sprite texture and a soft radial alpha mask.

## Spawn Model

The first GPU-only implementation uses a fixed-capacity, index-driven spawn
window per frame:

- CPU computes `spawnCount = floor(emissionAccumulator + rate * deltaTime)`.
- CPU passes `spawnCursor` and `spawnCount` to the compute shader.
- A particle can spawn when it is currently dead and its index falls inside the
  circular spawn window.
- Burst requests add to the same `spawnCount`.

This is intentionally simple and GPU-only for particle state. It may skip some
spawns when the system is saturated, which is acceptable for this slice.

## Public API Shape

`GPUParticleSystem` exposes:

- `Initialize(IRenderer*, updateComputeShaderPath, framesInFlight)`
- `Shutdown()`
- `Configure(desc)` for capacity-changing resets
- lightweight runtime setters for emission, acceleration, drag, emitter
  position, and emitting state
- `Emit(count)` for bursts
- `Update(deltaTime, frameIndex, cameraPosition, cameraUp)`
- `GetInstanceBuffer(frameIndex)` and `GetInstanceCount()`

There is no public `Particle` vector and no CPU-side particle update.

## Render Integration

The example attaches a normal `MeshRenderer` to a scene node:

- Upload fixed billboard quad mesh from `CreateParticleBillboardMeshData()`.
- Bind the GPU particle system's current frame `InstanceBufferHandle` on the
  renderer component.
- Use a blended/depth-write-off particle material.
- Disable frustum culling for the renderer component for now because the CPU no
  longer knows tight bounds.

## Validation

Required checks:

- Compile shaders with `engine/shaders/compile_shaders.sh`.
- Build the example with `cmake --build build --target particles`.
- Run a fixed-frame smoke pass:

```sh
build/bin/particles --fixed-frame=3 \
  --screenshot build/particles_smoke.bmp \
  --exit-after-screenshot \
  --perf-report build/particles_smoke.json
```

## Future Work

- GPU prefix-sum or freelist compaction for exact spawn counts.
- GPU alive count and indirect draw count.
- GPU sorting for high-quality translucent overlap.
- Texture atlas frame interpolation.
- Depth collision or signed-distance-field collision.
- RenderGraph-native buffer barriers for custom compute passes that are not
  issued before frame extraction.
