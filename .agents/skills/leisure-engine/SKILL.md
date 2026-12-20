---
name: leisure-engine
description: Build, extend, debug, review, test, package, or use the C++20 Leisure Engine and its public APIs. Use for engine/runtime/game/example work involving lifecycle, scenes/components, resources and model loading, shaders/materials, Vulkan/Metal/D3D12/WebGPU RHI, browser examples, RenderGraph, forward/deferred rendering, shadows, post processing, render textures, instancing, particles, transparency, animation, physics, input/events, UI, audio, terrain, serialization, localization, memory allocation, performance, threading, packaging, or backend conformance.
---

# Leisure Engine

## Establish scope

1. Read the repository-root `AGENTS.md`; treat it as authoritative policy.
2. Inspect the relevant public headers under `engine/include/leisure/` before changing an API.
3. Read only the references needed for the task:
   - lifecycle, scenes, components, cameras, input/events, localization: [core-scene-input.md](references/core-scene-input.md)
   - resources, models, shaders, materials, runtime paths: [assets-shaders-materials.md](references/assets-shaders-materials.md)
   - rendering, RenderGraph, RHI, shadows, post effects, particles: [rendering.md](references/rendering.md)
   - browser WebGPU, Emscripten builds and local validation: [WebGPU guide](../../../docs/WEBGPU_RHI_INTEGRATION_PLAN_ZH.md)
   - Gaussian PLY, 3DGS composition and the two [synthetic and Bonsai examples](../../../examples/gaussian_splatting/README.md): [3DGS implementation](../../../docs/3DGS_IMPLEMENTATION_ZH.md), plus rendering/assets references below
   - animation, physics, audio, terrain, UI, serialization: [systems.md](references/systems.md)
   - build, examples, tests, packaging, change checklist: [development.md](references/development.md)
4. Treat public headers and implementation as truth when a reference is stale. Update this skill in the same change so it becomes current again.

## Work in the correct layer

- Add user-facing contracts under `engine/include/leisure/`; keep backend details private under `engine/src/`.
- Keep renderer-facing code backend-independent. Route backend construction
  through the RHI factory. D3D12, Vulkan, Metal and browser WebGPU are implemented. Treat
  Windows/D3D12 as the primary development target unless another platform is
  explicitly requested.
- Engine and standalone RHI configurations prefer high-performance graphics.
  Verify the selected adapter when comparing frame times, especially on WebGPU.
- Prefer handles and explicit ownership. Do not introduce `shared_ptr` outside the repository allowlist without architectural justification.
- Use C++20 without modules. Preserve offline configuration: required third-party source must be vendored under `third_party/`.
- Prefer `Application`/`Engine` lifecycle APIs, Scene components, `RenderAssetManager`, shader assets, and RenderGraph over backend-specific shortcuts.
- Add or update a focused example when introducing visible runtime behavior.

## Implement and validate

1. Trace an existing neighboring feature from public API through implementation, CMake, shader/assets, example, and tests.
2. Make the smallest coherent change across those layers.
3. Compile changed Slang shaders when applicable.
4. Configure/build the narrowest affected targets, then run focused tests. Use display smoke or RHI conformance tests for visual/backend changes.
5. Update `Readme.md`, architecture docs/ADRs, and this skill when behavior, APIs, workflows, examples, limitations, or feature coverage changed.

## Keep the skill synchronized

For every engine-source change, explicitly check whether any file in this skill needs updating. At minimum review the feature inventory and routing in the five references. A change is incomplete when it makes these instructions materially inaccurate.
