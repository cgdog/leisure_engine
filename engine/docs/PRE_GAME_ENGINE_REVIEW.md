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

- `RuntimePaths` executable and writable-directory discovery
- `ResourceLocator` named mounts and structured resolution diagnostics
- explicit `engine://`, `game://`, `user://`, and `cache://` identifiers
- engine-owned resource and render-asset managers
- normalized cache keys for textures, meshes, models, and environment maps
- normalized external and embedded model texture paths

Recommended game usage:

```cpp
leisure::Engine engine;
engine.Initialize(config);
auto model = engine.LoadModel("game://models/player.glb");
if (!model) LOG_ERROR("{}", model.error);
```

## P0 Implemented: Runtime Asset CMake Helper

Problem: every game target otherwise has to repeat shader and asset copy rules.

Implemented:

- `cmake/LeisureRuntimeAssets.cmake`
- `leisure_copy_runtime_assets(target ASSET_ROOT path)`
- optional `ASSET_DIRECTORIES` for copying selected subdirectories under
  `assets/`
- every `.slang` source under `ASSET_ROOT` is compiled and staged beside the
  game-owned source automatically; engine and game asset namespaces remain
  separate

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

## P1 Implemented: Engine-Owned Resource Context

`Engine` owns `RuntimePaths`, `ResourceLocator`, `ResourceManager`, and
`RenderAssetManager`. Subsystems and applications share the same logical
resource namespace through documented accessors; physical paths are exposed
only at explicit filesystem or backend boundaries.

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
- private glTF and FBX model importers
- `ProceduralMeshFactory`
- `EnvironmentMapLoader`
- shared `ResourceLocator`

Render-handle registration should stay in `RenderAssetManager`, not in the
file-loading layer. `RenderAssetManager::LoadTexture` already registers loaded
textures with the active renderer, and `InstantiateModel` registers imported
textures before binding material texture paths to scene nodes.

## P2 Recommended Next: Automated Non-Rendering Tests

Rendering examples are valuable, but game development needs fast checks for
systems that do not require a graphics device.

Good first targets:

- input action phase transitions
- save migrations/checksum fallback
- resource path resolution
- overlay layout measurement
- terrain height sampling
