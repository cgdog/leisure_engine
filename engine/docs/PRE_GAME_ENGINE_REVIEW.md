# Pre-Game Engine Review

Status: 2026-06-27

This review focuses on what should be in place before `leisure_game` moves
from prototype scenes into sustained feature development.

## P0 Implemented: Stable Runtime Asset Loading

Problem: game assets are usually launched from IDEs, build directories,
packaged directories, and editor tooling. The engine previously used the raw
path string as both file path and cache key, which made relative paths fragile
and could duplicate resources.

Implemented:

- `ResourceManager::Config::search_paths`
- `ResourceManager::AddSearchPath`
- `ResourceManager::SetSearchPaths`
- `ResourceManager::ClearSearchPaths`
- `ResourceManager::ResolvePath`
- normalized cache keys for textures, meshes, glTF models, and environment maps
- normalized glTF external image paths and embedded resource paths

Recommended game usage:

```cpp
leisure::ResourceManager::Config resource_config;
resource_config.search_paths.push_back(
    (ExecutableDir(argv[0]) / "assets").string());
leisure::ResourceManager resources(engine.GetDevice(), resource_config);
```

## P0 Implemented: Runtime Asset CMake Helper

Problem: every game target otherwise has to repeat shader and asset copy rules.

Implemented:

- `cmake/LeisureRuntimeAssets.cmake`
- `leisure_copy_runtime_assets(target ASSET_ROOT path)`
- optional `ASSET_DIRECTORIES` for copying selected subdirectories under
  `assets/`

Recommended game usage:

```cmake
include("${leisure_engine_SOURCE_DIR}/cmake/LeisureRuntimeAssets.cmake")
leisure_copy_runtime_assets(
    leisure_game
    ASSET_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/assets")
```

## P1 Implemented: Game-Level Loop Exit

Problem: examples often exit through `engine.GetWindow()->RequestClose()`,
which couples game flow to the platform window layer.

Implemented:

- `EngineConfig::application_name`
- `Engine::RequestShutdown`
- `Engine::IsRunning`
- `Engine::IsShutdownRequested`
- null checks around platform/RHI/swapchain factory creation

Game code should request shutdown through `Engine`, not the window, unless it is
directly testing platform behavior.

## P1 Recommended Next: Engine-Owned Resource Context

`ResourceManager` is still application-owned. That keeps lifetime explicit, but
as the game grows the engine should probably offer an optional resource context
that also knows shader and asset roots. That would reduce repeated setup code
around scenes, UI, post processing, and game systems.

Suggested direction:

- `EngineConfig::asset_search_paths`
- `EngineConfig::shader_search_paths` or a shared runtime path service
- optional `Engine::GetResourceManager`

## P1 Recommended Next: Input Routing Policy

The input system is already useful, and examples manually query Tool UI capture.
Formal game development will benefit from a shared policy layer so gameplay,
debug tools, camera controls, and future runtime menus do not each hand-roll
capture checks.

Suggested direction:

- define an input context stack or action-map priority model
- expose a common helper for Tool UI capture suppression
- keep low-level device state available for diagnostics

## P2 Recommended Next: ResourceManager Split

`resource_manager.cpp` now handles texture loading, glTF parsing, procedural
mesh generation, environment baking, tangent/normal generation, and animation
import. This is workable but large. Split it once game asset formats stabilize.

Suggested direction:

- `TextureLoader`
- `GLTFLoader`
- `ProceduralMeshFactory`
- `EnvironmentMapLoader`
- shared `ResourcePathResolver`

Render-handle registration should stay in `RenderAssetManager`, not in the
file-loading layer. `RenderAssetManager::LoadTexture` already registers loaded
textures with the active renderer, and `CreateGLTFSceneInstance` registers
glTF textures before binding material texture paths to scene nodes.

## P2 Recommended Next: Automated Non-Rendering Tests

Rendering examples are valuable, but game development needs fast checks for
systems that do not require a graphics device.

Good first targets:

- input action phase transitions
- save migrations/checksum fallback
- resource path resolution
- overlay layout measurement
- terrain height sampling
