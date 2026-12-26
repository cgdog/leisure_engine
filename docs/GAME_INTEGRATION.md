# Game integration and packaging

[Leisure Engine](../Readme.md) · [Using the engine from a game project](#using-the-engine-from-a-game-project) · [Packaging](#packaging)

## Using the engine from a game project

When a game target consumes the engine with `add_subdirectory` or
`FetchContent`, include the runtime-asset helper and attach engine shaders to
the executable target:

```cmake
include("${leisure_engine_SOURCE_DIR}/cmake/LeisureRuntimeAssets.cmake")

add_executable(leisure_game src/main.cpp)
target_link_libraries(leisure_game PRIVATE leisure_engine)
leisure_copy_runtime_assets(
    leisure_game
    ASSET_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/assets")
```

`leisure_copy_runtime_assets` freshly compiles and attaches the engine's
packaged SPIR-V plus Windows DXIL to the target. It also compiles every
application-owned `.slang` file below `ASSET_ROOT` and stages those artifacts
under `resources/game`; application assets never enter the engine namespace.
Shipping adjacent `.spv` and `.dxil` artifacts keeps Vulkan and D3D12 startup
off the in-process compiler path; Slang source remains available for reflection
and development fallback.

The engine discovers its executable and standard packaged resource roots.
Game code uses logical resource identifiers and never derives paths from
`argv[0]` or the current working directory:

```cpp
leisure::EngineConfig config;
config.application_name = "Leisure Game";

leisure::Engine engine;
const auto initialization = engine.Initialize(config);
if (!initialization) {
    LOG_ERROR("Engine initialization failed: {}", initialization.message);
    return 1;
}

auto* render_assets = engine.GetRenderAssets();

auto model = engine.LoadModel(
    "game://models/concept_kit/outpost.glb");
if (!model) {
    LOG_ERROR("{}", model.error);
}
engine.LoadEnvironmentMap("game://environments/studio.hdr", 512);
auto cube = render_assets->CreateProceduralMesh("cube");
```

Ordinary game code should use `Engine::LoadModel` for format-neutral glTF,
GLB, and FBX loading plus scene instantiation, and prefer
`RenderAssetManager::CreateMaterial` for
shader-backed materials and `RenderAssetManager` for mesh-upload,
texture-registration, advanced model instantiation, and environment-map handles.
`RenderAssetManager::LoadTexture` registers loaded textures automatically, and
the model instantiator registers imported textures before
binding material texture paths. ResourceManager-owned meshes, textures, and
models cross into RenderAssetManager as typed resource handles; temporary
observers stay inside the manager boundary. A `Material` stores a
`ShaderHandle` plus parameter values, while the renderer owns and caches
concrete backend pipeline variants selected from the Shader pass.
`IRenderer` remains public for advanced rendering systems such as RenderGraph
passes, render textures, compute dispatch, post processing, shadow helpers,
and dynamic GPU buffers.

Use `Engine::LoadEnvironmentMap(path, cube_face_size)` when game code wants to
load an HDR/EXR environment, apply IBL textures to the active scene, and create
the standard fullscreen skybox node in one call. Use `Engine::CreateSkybox`
directly when a cube texture handle is already available.

For expensive generated meshes, use a stable cache key and query
`RenderAssetManager::FindMesh(key)` before building the CPU `MeshData`; this
avoids regenerating and reuploading unchanged terrain, water, or debug meshes.

Scene-facing code should use `leisure::Material` for node materials. For a
normal single-camera game, call `Scene::SetActiveCamera(&camera)` once and let
the engine update that camera's aspect ratio and scene render view each frame.
Create ordinary scene lighting with `Scene::CreateLight(...)`, retain its
`SceneNodeHandle`, and resolve the component with `Scene::GetLight(...)` when it
is needed. For immediate one-time configuration, use
`Scene::CreateLightForSetup(...)`. Avoid constructing `AmbientLight`,
`DirectionalLight`, or other frame-data light structs in gameplay code. Those
structs remain renderer-facing data for low-level render systems and
light-culling examples.
For entity-owned per-frame game logic, attach a `SceneScript` or use
`Scene::CreateUpdateScript(...)`. Product-wide lifecycle work belongs in an
`Application::OnUpdate` override or the `ApplicationCallbacks::on_update`
adapter passed to `Engine::Run`.
Use `Scene::SetRenderView`, `Scene::AddRenderView`, or `Scene::ClearRenderViews`
only for custom camera routing such as split screen, render textures, or
manual RenderGraph passes. `FrameParams` and `MaterialParameters` remain
advanced renderer data types for RenderGraph, compute, post-processing, and
other low-level extensions rather than normal gameplay plumbing.
Scene nodes get their Shader from their Material. Low-level pipeline handles
are reserved for explicit RenderGraph, compute, shadow, and post-process work.

Do not include per-camera, per-object, or per-scene values in Shader or pipeline
keys. Camera matrices, object transforms, time, lighting, fog, and similar
frame data are supplied through frame data, push constants, descriptors, or
material parameters. Pipeline caching is for fixed GPU state such as shaders,
vertex layout, topology, raster/depth/blend state, and render-target/depth
formats. `Material::GetRenderState()` owns topology, polygon mode, culling,
depth, blending, and render queue; Shader passes own only programs and semantic
pass roles. The renderer combines Shader variants, Material state, and render
targets into concrete pipeline variants when needed.

Set `EngineConfig::application_name` for the game name reported to the RHI and
call `Engine::RequestShutdown()` from game logic when the main loop should
exit without reaching through the platform window API.
Call `Engine::SetFullscreen(true)` to enter borderless desktop fullscreen and
`Engine::SetFullscreen(false)` to restore the previous windowed bounds.

## Packaging

Generate a self-contained ZIP through the CMake `package` target or CPack:

```sh
cmake --build build --target package
# Equivalent after configuration:
cpack --config build/CPackConfig.cmake -G ZIP
```

The archive is written under `build/`. Its top-level application directory
contains the example executables, Slang compiler plugins, and dynamic libraries
in the same directory. It deliberately omits the build-time `slangc` executable;
runtime fallback compilation stays inside the application process. On Windows
the explicit runtime set includes `dxcompiler.dll`, so DXIL fallback does not
resolve from a developer SDK `PATH`. Engine shaders and example assets remain
under `resources/engine/shaders/` and `resources/game/`.

Windows packages copy only project-owned runtime components explicitly. They
use the Vulkan loader and MSVC runtime supplied by the operating system or the
documented platform prerequisites instead of redistributing arbitrary DLLs
discovered from the build machine.

On macOS the package also contains the Vulkan loader, MoltenVK, and a local ICD
manifest, so it does not rely on `VULKAN_SDK` at runtime.
