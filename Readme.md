# Leisure Engine

Leisure Engine is an experimental C++20 rendering and game-engine project. It currently uses Vulkan as its graphics backend and Slang for shader authoring and reflection, while keeping public rendering APIs suitable for future Metal and D3D12 backends.

## Current Features

- Backend-independent RHI interfaces with a Vulkan implementation.
- Graphics and compute pipelines.
- Slang shader compilation and reflection without source-parser fallbacks.
- Reflected textures, samplers, uniform buffers, storage buffers, and push constants.
- glTF loading and metallic-roughness PBR rendering.
- CPU property animation for callback-bound float, vector, quaternion, transform, and material values.
- glTF node, skin, and animation loading with CPU skeletal evaluation and GPU vertex skinning.
- GPU-baked irradiance, prefiltered environment maps, BRDF LUTs, and optional skybox rendering.
- Directional lights with 1-4 cascade shadow maps, stable texel snapping, configurable bias, and 3x3 PCF.
- A backend-independent `GameUI` layer, currently implemented internally with Dear ImGui 1.92.6.
- Jolt-backed rigid-body physics and a backend-independent character controller.
- GPU instanced rendering with per-instance transforms and colors.
- Built-in FPS, frame-time, CPU-time, draw-call, and triangle statistics.
- Procedural meshes including cube, quad, sphere, icosphere, capsule, cylinder, and cone.
- Event, keyboard, mouse, and camera-controller systems.

Vulkan is the only functional RHI backend. Metal and D3D12 are planned but are currently placeholders.

## Requirements

- CMake 3.26 or newer.
- A C++20 compiler.
- Ninja, Make, Visual Studio, or another CMake-supported build tool.
- A Vulkan SDK that includes Vulkan, Slang headers, the Slang runtime library, and `slangc`.

The project expects `VULKAN_SDK` to point at the installed SDK:

```sh
# macOS/Linux
export VULKAN_SDK="/path/to/VulkanSDK/<version>/<platform>"
export PATH="$VULKAN_SDK/bin:$PATH"
```

On Windows, set `VULKAN_SDK` through the Vulkan SDK installer or the developer shell:

```bat
set VULKAN_SDK=C:\VulkanSDK\<version>
set PATH=%VULKAN_SDK%\Bin;%PATH%
```

All other dependencies are vendored under `third_party/`.

## Build

From the repository root:

```sh
cmake -S . -B build -DLEISURE_RHI_BACKEND=VULKAN
cmake --build build
```

Runtime binaries, shaders, and example assets are copied to `build/bin`.

After editing a Slang shader, regenerate checked-in SPIR-V files before rebuilding:

```sh
engine/shaders/compile_shaders.sh
cmake --build build
```

## Examples

Run examples from the repository root:

```sh
./build/bin/primitives
./build/bin/gltf_demo
./build/bin/custom_shader
./build/bin/resource_test
./build/bin/directional_shadow
./build/bin/animation_demo
./build/bin/transparency
./build/bin/split_screen
./build/bin/input_system
./build/bin/events
./build/bin/physics_falling
./build/bin/physics_character
./build/bin/instancing
```

The main rendering examples are:

- `primitives`: procedural meshes, including Capsule, with Blinn-Phong rendering.
- `gltf_demo`: `DamagedHelmet.glb`, PBR, GPU-baked IBL, and an optional skybox.
- `custom_shader`: user-defined Slang material parameters and reflection.
- `directional_shadow`: directional lighting, compute dispatch, cascaded shadows, and live `GameUI` controls.
- `animation_demo`: callback-based property animation plus glTF skeletal animation and GPU skinning using `Fox.glb`.
- `transparency`: opaque/transparent ordering and blending.
- `split_screen`: multiple cameras, viewports, and render layers.
- `input_system`: device-independent keyboard/mouse actions.
- `events`: console-only validation of the event bus and typed events.
- `physics_falling`: Jolt rigid bodies rendered with PBR, IBL, and cascaded shadows.
- `physics_character`: capsule character controller on uneven terrain, obstacles, and bridges.
- `instancing`: one instanced draw updating 400 independently transformed cubes.

Use the arrow keys in `directional_shadow` to orbit the camera. Its `GameUI` panel controls shadow enablement, cascade count and visualization, split distribution, distance, bias, light direction, and intensity.

## GameUI

Applications use the backend-independent `leisure::GameUI` interface. Enable it in `EngineConfig` and build widgets in the UI callback:

```cpp
#include <leisure/core/engine.h>
#include <leisure/ui/game_ui.h>

leisure::EngineConfig config;
config.enable_game_ui = true;

leisure::Engine engine;
engine.Initialize(config);
engine.SetUICallback([](leisure::GameUI& ui) {
    ui.SetNextWindowSize(320.0f, 0.0f);
    if (ui.BeginWindow("Tools")) {
        ui.Text("Leisure Engine");
    }
    ui.EndWindow();
});
```

`GameUI` currently provides windows, text, separators, checkboxes, buttons, integer/float/angle sliders, combo boxes, and keyboard/mouse capture queries. The engine owns UI initialization, per-frame setup, command recording, swapchain handling, and shutdown.

Window size/position and display dimensions are also exposed through
backend-independent methods so reusable overlays do not depend on Dear ImGui
types.

Dear ImGui, GLFW integration, and Vulkan rendering are private implementation details under `engine/src/ui/`. Examples and engine users should not include `<imgui.h>` or use `ImGui::*`. Replacing the UI library should only require another internal `GameUIBackend` implementation.

## Animation

The animation layer is declared in `<leisure/animation/animation.h>`:

- `PropertyAnimator` owns callback-backed keyframe tracks for application and engine properties.
- `SkeletalAnimator` evaluates glTF translation, rotation, and scale channels, including step, linear, and cubic-spline interpolation.
- `GPUSkinningPalette` owns one joint-matrix storage buffer per frame in flight and binds it to `gJointMatrices`.

`ResourceManager::LoadGLTF` imports node hierarchies, mesh instances, joints, weights, inverse bind matrices, skins, and animation clips. The built-in PBR and Blinn-Phong vertex shaders apply up to four joint influences when a skinning palette is bound.

`animation_demo` shows a procedural cube driven by CPU property tracks beside an animated glTF fox driven by `SkeletalAnimator` and `GPUSkinningPalette`. Its `GameUI` panel controls playback, speed, clip selection, seeking, material mode, and camera azimuth.

## Compute Pipelines

Compute shaders use the same Slang reflection and `MaterialParameters` system as graphics shaders:

```cpp
auto shader = renderer->LoadShader(shader_path, "main");
auto pipeline = renderer->CreateComputePipeline(shader);
auto buffer = renderer->CreateBuffer(
    byte_size, leisure::RHIBufferUsage::Storage, initial_data);

leisure::MaterialParameters parameters;
parameters.SetBuffer("gValues", buffer);
parameters.SetFloat("multiplier", 2.0f);

renderer->DispatchCompute(
    command_buffer, pipeline, group_count_x, 1, 1, parameters);
```

Record compute work in `Engine::SetPreRenderCallback`. The renderer inserts its compute memory barrier after dispatch so following GPU work can consume shader writes.

## Cascaded Directional Shadows

`leisure::CascadedShadowMap` owns a depth texture array, one uniform buffer per frame in flight, and the depth-only shadow pipeline. A typical frame performs:

1. Update the camera, directional light, and scene transforms in `SetRenderCallback`.
2. Call `CascadedShadowMap::Update`.
3. Apply shadow resources to scene materials with `ApplyToMaterial`.
4. Call `CascadedShadowMap::Render` from `SetPreRenderCallback`.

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

## Performance Statistics

Enable the shared performance module and overlay with:

```cpp
leisure::EngineConfig config;
config.enable_performance_stats = true;
```

This automatically enables the `GameUI` backend and displays FPS, smoothed
frame time, CPU frame time, executed draw calls, and rendered triangles.
Renderer statistics include additional views, instance counts, and shadow
passes. The latest values are available through
`Engine::GetPerformanceStats()`.

All windowed examples enable this overlay. The `events` example is
console-only, so it does not create a `GameUI` frame.

## Project Layout

```text
engine/include/leisure/        Public engine and RHI APIs
engine/include/leisure/animation/ Public animation API
engine/include/leisure/physics/ Public backend-independent physics API
engine/include/leisure/ui/     Public backend-independent GameUI API
engine/src/                    Engine implementation
engine/src/physics/backend/jolt/ Private Jolt implementation
engine/src/rhi/backend/vulkan/ Vulkan backend
engine/src/ui/                 GameUI backend, currently Dear ImGui
engine/shaders/                Slang sources and generated SPIR-V
examples/                      Validation programs
third_party/                   Vendored dependencies
```

Additional architecture and contributor guidance is documented in `AGENTS.md`.

## Known Limitations

- Vulkan is the only implemented backend.
- Jolt is the only implemented physics backend.
- The renderer and resource APIs are still evolving.
- The current internal `GameUI` backend uses Dear ImGui with GLFW and Vulkan.
- `GameUI` intentionally exposes a small common widget set rather than every Dear ImGui feature.
- Skeletal animation is evaluated on the CPU; skinning itself runs in the vertex shader.
- Compute dispatch is currently exposed through the renderer's material/reflection binding model.
- Performance statistics are CPU-side and command-recording based; GPU timestamp queries are not implemented yet.
- There are no project-wide CTest tests yet; rendering regressions are validated through the examples.
