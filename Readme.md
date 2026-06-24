# Leisure Engine

Leisure Engine is an experimental C++20 rendering and game-engine project. It currently uses Vulkan as its graphics backend and Slang for shader authoring and reflection, while keeping public rendering APIs suitable for future Metal and D3D12 backends.

## Current Features

- Backend-independent RHI interfaces with a Vulkan implementation.
- Graphics and compute pipelines.
- Slang shader compilation and reflection without source-parser fallbacks.
- Reflected textures, samplers, uniform buffers, storage buffers, and push constants.
- glTF loading and metallic-roughness PBR rendering.
- GPU-baked irradiance, prefiltered environment maps, BRDF LUTs, and optional skybox rendering.
- Directional lights with 1-4 cascade shadow maps, stable texel snapping, configurable bias, and 3x3 PCF.
- Engine-integrated Dear ImGui 1.92.6 using the GLFW and Vulkan backends.
- Procedural meshes and a small scene/node layer.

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
```

The main rendering examples are:

- `primitives`: procedural meshes with Blinn-Phong rendering.
- `gltf_demo`: `DamagedHelmet.glb`, PBR, GPU-baked IBL, and an optional skybox.
- `custom_shader`: user-defined Slang material parameters and reflection.
- `directional_shadow`: directional lighting, compute dispatch, cascaded shadows, and live ImGui controls.

Use the arrow keys in `directional_shadow` to orbit the camera. Its ImGui panel controls shadow enablement, cascade count and visualization, split distribution, distance, bias, light direction, and intensity.

## Engine ImGui

ImGui is linked publicly by the `leisure_engine` CMake target. Enable it in `EngineConfig`, include `<imgui.h>`, and build widgets in the UI callback:

```cpp
#include <imgui.h>

leisure::EngineConfig config;
config.enable_imgui = true;

leisure::Engine engine;
engine.Initialize(config);
engine.SetUICallback([] {
    ImGui::Begin("Tools");
    ImGui::TextUnformatted("Leisure Engine");
    ImGui::End();
});
```

The engine owns ImGui initialization, per-frame setup, Vulkan command recording, and shutdown. Application code should only build widgets in `SetUICallback`.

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

## Project Layout

```text
engine/include/leisure/        Public engine and RHI APIs
engine/src/                    Engine implementation
engine/src/rhi/backend/vulkan/ Vulkan backend
engine/src/ui/                 Dear ImGui integration
engine/shaders/                Slang sources and generated SPIR-V
examples/                      Validation programs
third_party/                   Vendored dependencies
```

Additional architecture and contributor guidance is documented in `AGENTS.md`.

## Known Limitations

- Vulkan is the only implemented backend.
- The renderer and resource APIs are still evolving.
- ImGui's active renderer backend is Vulkan-specific internally.
- Compute dispatch is currently exposed through the renderer's material/reflection binding model.
- There are no project-wide CTest tests yet; rendering regressions are validated through the examples.
