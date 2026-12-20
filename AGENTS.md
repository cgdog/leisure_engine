# AGENTS.md

This file gives AI agents the project context needed to work on `leisure_engine`.

## Project Skill Maintenance

Use the repository skill at `.agents/skills/leisure-engine/SKILL.md` for Leisure
Engine implementation, debugging, review, testing, packaging, and game/example
integration work. Its references are the maintained AI-facing capability and
workflow guide for the engine.

Every change to engine source or shaders under `engine/include/`, `engine/src/`,
or `engine/shaders/` must review the Leisure Engine skill in the same change.
Update `SKILL.md` and/or its `references/` whenever the change affects public
APIs, behavior, architecture, supported features or formats, examples, build or
packaging steps, limitations, or validation guidance. A source change is not
complete if it leaves the skill materially inaccurate. In the final handoff,
state which skill files were updated, or explicitly state that the skill was
reviewed and required no content change.

## Project Overview

`leisure_engine` is an in-development C++ game engine. The current focus is rendering, physics, input/events, animation, terrain, audio, serialization, a small scene layer, resource loading, engine-integrated tooling, runtime HUD rendering, and example programs used to validate engine features.

- Language: C++20.
- Build system: CMake.
- IDE: VS Code.
- Primary development platform: Windows 11 with D3D12. Prioritize Windows and
  D3D12 implementation, debugging, and validation unless the user explicitly
  requests another platform. Linux and macOS development and native regression
  work are deferred to later platform passes; keep public APIs backend-neutral
  so those backends remain maintainable.
- Shader language: Slang (`.slang`), compiled to DXIL for D3D12, SPIR-V for
  Vulkan, MSL for Metal and offline WGSL for WebGPU.
- Current graphics backends: D3D12, Vulkan, Metal and browser WebGPU.
- Current physics backend: Jolt Physics 5.5.0.
- Potential future graphics backends may be added behind the existing RHI.

Every graphics feature or fix must preserve the engine's backend-neutral
rendering contract across D3D12, Vulkan, Metal and WebGPU. Define the canonical
coordinate, texture/UV, resource-state, shader-binding, and synchronization
behavior first, then audit each backend's explicit native mapping. Do not fix
one backend by introducing an unexplained shader-space flip, winding change,
binding alias, or other behavior that makes the remaining backends diverge.
See `docs/RENDERING_COORDINATE_CONVENTIONS.md` for the coordinate and UV
contract.

Do not use C++20 modules.

## Repository Layout

- `engine/`: core engine library.
- `engine/include/leisure/`: public engine headers and user-facing API.
- `engine/include/leisure/animation/`: public property, skeletal-animation, and GPU-skinning helpers.
- `engine/include/leisure/physics/`: public backend-independent physics API.
- `engine/include/leisure/ui/`: public backend-independent `ToolUI`,
  `OverlayUI`, audio debug UI, and performance overlay APIs.
- `engine/include/leisure/render/`: public renderer, Render Texture,
  RenderGraph, shadow, and post-processing APIs.
- `engine/src/`: engine implementation.
- `engine/src/animation/`: animation evaluation and GPU skinning-palette implementation.
- `engine/src/physics/backend/jolt/`: private Jolt integration.
- `engine/src/rhi/backend/d3d12/`: D3D12 RHI implementation details.
- `engine/src/rhi/backend/vulkan/`: Vulkan RHI implementation details.
- `engine/src/rhi/backend/metal/`: Metal RHI implementation details.
- `engine/src/rhi/backend/webgpu/`: WebGPU via a local Emdawnwebgpu port.
- `examples/web/`: browser shell and example catalog. See
  `docs/WEBGPU_RHI_INTEGRATION_PLAN_ZH.md` for build and test commands.
- `engine/src/ui/`: internal `ToolUI` backends, currently Dear ImGui with
  GLFW plus D3D12, Vulkan, Metal, or WebGPU, and the lightweight runtime overlay
  renderer.
- `cmake/LeisureRuntimeAssets.cmake`: helper function for attaching engine
  shaders and game asset roots to external executable targets.
- `cmake/LeisurePackaging.cmake`: runtime installation and ZIP/CPack rules.
- `examples/`: development examples used to validate features.
- `examples/primitives/`: renders procedural primitives such as quad, sphere, capsule, cylinder, cube, icosphere, and cone.
- `examples/gltf_demo/`: loads a glTF model and renders a PBR material setup with GPU-baked IBL textures.
- `examples/directional_shadow/`: validates compute dispatch, `ToolUI`, and directional-light cascaded shadow maps.
- `examples/animation_demo/`: validates CPU property animation, glTF skeletal animation, GPU skinning, and animation controls through `ToolUI`.
- `examples/physics/`: validates rigid bodies and capsule character control with PBR, IBL, and CSM shadows.
- `examples/instancing/`: validates dynamic GPU instanced rendering.
- `examples/render_texture/`: renders one scene layer into a texture and
  samples it through the normal material texture path.
- `examples/post_processing/`: validates HDR post processing, built-in
  effects, a custom effect, and live `ToolUI` controls.
- `examples/runtime_overlay/`: validates the runtime `OverlayUI` HUD path,
  including panels, labels, progress bars, screen/world lines, and world-space labels.
- `examples/frustum_culling/`: validates scene culling and related `ToolUI` controls.
- `examples/forward_plus_lights/`: validates Forward+ local light culling,
  point/spot/area lights, local shadows, and `ToolUI` controls.
- `examples/deferred_rendering/`: validates deferred geometry/lighting passes,
  local lights, local shadows, and deferred-specific materials.
- `examples/terrain/`: validates height-grid terrain generation and sampling.
- `examples/audio/`: validates streamed music, one-shots, 2D/3D audio,
  mixer buses, and the audio debug UI.
- `examples/serialization/`: validates versioned save data, migrations,
  checksum validation, async writes, and backup recovery.
- `engine/shaders/`: engine-owned Slang shader sources and generated `.spv`
  files only. Example-owned shaders live below the owning example's `assets/`
  directory; reusable example-only shaders live under
  `examples/common/assets/`.
- `engine/shaders/post_processing/`: shared fullscreen, bloom, vignette,
  tone-mapping, and engine-provided post-process shaders.
- `third_party/`: vendored dependencies.
- `editor/`: standalone editor application, built only when
  `LEISURE_BUILD_EDITOR=ON`.
- `editor/docs/`: editor architecture and implementation planning documents.

## Build And Run

Typical build:

```sh
cmake -S . -B build
cmake --build build --config Debug
```

The root `CMakeLists.txt` sets C++20, builds `engine`, `examples`, and `third_party`, and writes runtime binaries to `build/bin`.

Third-party dependencies used by the normal build must be vendored as source
under `third_party/` and built from local files. Do not use `FetchContent`,
`ExternalProject`, configure-time downloads, or package-manager bootstrap steps
for required dependencies. A developer must be able to delete `build/`, work
offline, run `cmake -S . -B build`, and configure successfully without network
access. When adding or updating a dependency, place the needed source and
license files under `third_party/` and wire it into CMake from that local path.

Normal builds compile every backend supported by the target platform: D3D12
and Vulkan on Windows, Metal and Vulkan on macOS, Vulkan on Linux, and WebGPU
in a separate Emscripten build. The
runtime backend is selected only through `EngineConfig::graphics_backend`:

```cpp
leisure::EngineConfig config;
config.graphics_backend = leisure::RHIBackend::Vulkan;
```

The shared example command line maps `--graphics-backend=d3d12`, `vulkan`, or
`metal` into that field; a single Windows executable can therefore launch with
D3D12 or Vulkan without rebuilding. Web builds default to `webgpu`.

Compile shaders with:

```sh
engine/shaders/compile_shaders.sh
```

This script prefers `LEISURE_SLANGC_EXECUTABLE`, then
`$SLANG_ROOT/bin/slangc`, then `slangc` on `PATH`. The Vulkan SDK's bundled
compiler is only a final legacy fallback.

CMake discovers Slang either through `slangConfig.cmake` or through a complete
SDK binary layout containing headers, the runtime library, `slangc`, and the
required compiler plugins. It prefers `LEISURE_SLANG_ROOT` or `SLANG_ROOT`
before the legacy `VULKAN_SDK` fallback and repository-local Slang
installations. An explicitly selected root also refreshes stale cached package
and compiler paths so all Slang components come from the same SDK.
Configuration must fail if any required component is missing.
Runtime C++ code must not reconstruct the SDK path from environment variables.

Create the distributable ZIP with:

```sh
cmake --build build --target package
```

The package keeps application executables, dynamically loaded Slang plugins,
and runtime libraries together at its top level, but omits the build-time
`slangc` executable. Runtime shader fallback compiles in process through the
Slang library. Keep shaders and assets in their existing subdirectories. On
Windows, package project-owned runtime components explicitly; do not recursively
copy OS, API-set, Vulkan-loader, or MSVC-runtime DLLs discovered on the build
machine.

External game targets can include `cmake/LeisureRuntimeAssets.cmake` and call
`leisure_copy_runtime_assets(target ASSET_ROOT /path/to/assets)` to copy engine
shaders and the game's runtime asset root beside the executable. Every Slang
source below `ASSET_ROOT` is compiled to current SPIR-V and, on Windows, DXIL
and staged only under `resources/game`.

## Architecture Notes

The engine builds a static library target named `leisure_engine`.

Main public layers:

- `leisure::Engine`: owns the application lifecycle, window, RHI device, swapchain, renderer, scene, command buffers, and frame sync objects.
- `EngineConfig::application_name` names the application for backend tools,
  and `Engine::RequestShutdown` is the preferred game-level way to exit the
  main loop.
- `EngineConfig::presentation_policy` expresses synchronized, low-latency
  tear-free, or uncapped/tearing-allowed product goals; each RHI maps that goal
  to native presentation behavior. `EngineConfig::frame_rate_limit` and
  `Engine::SetFrameRateLimit` provide independent CPU pacing.
- `Engine::SetFullscreen` enters or exits borderless desktop fullscreen while
  preserving the previous windowed bounds. Runtime framebuffer resize is
  applied at a safe frame boundary before acquiring the next swapchain image.
- `leisure::PerformanceStats`: records FPS, frame/CPU time, executed draw calls, and triangle counts.
- `leisure::MemorySystem`: owns tagged general allocation, a resettable frame arena, and CPU process/allocation telemetry consumed by `PerformanceStats`.
- `leisure::Scene` / `leisure::SceneNode`: handle-based hierarchy and component
  ownership. `Scene` performs render extraction; `SceneNode` does not construct
  draw calls.
- `leisure::IRenderer`: renderer-facing resource handles, graphics/compute pipeline creation, draw submission, compute dispatch, and depth-pass recording API.
- `leisure::RenderGraph`: per-frame pass graph with explicit texture reads,
  color/depth writes, backbuffer writes, stable dependency sorting, and
  user-defined execution callbacks.
- Render textures are renderer-owned textures created with
  `IRenderer::CreateRenderTexture`. They use the same `TextureHandle` and
  `MaterialParameters::SetTexture` path as loaded textures.
- `leisure::PostProcessing`: builds an HDR RenderGraph chain with bloom,
  custom effects, vignette, and a final optional tone-mapping/present pass.
- `leisure::CascadedShadowMap`: computes stable directional-light cascades and records depth-only shadow passes.
- `leisure::LocalShadowMap`: manages local-light shadow layers for point, spot,
  and area-light validation paths.
- `leisure::DeferredRendering`: builds the deferred geometry and lighting
  passes used by the deferred rendering example.
- `leisure::PropertyAnimator`: callback-backed CPU keyframe animation for arbitrary engine or application properties.
- `leisure::SkeletalAnimator`: evaluates glTF node animation and produces world transforms and skin matrices.
- `leisure::GPUSkinningPalette`: owns per-frame joint-matrix storage buffers and binds them to materials.
- `leisure::ToolUI`: backend-independent immediate-mode widgets and input-capture queries for debug, examples, and development tooling.
- `leisure::OverlayUI`: backend-independent runtime HUD canvas for panels,
  labels, progress bars, linear layout helpers, images, text, screen/world
  lines, and world-space labels.
- `leisure::PhysicsWorld` / `leisure::PhysicsCharacterController`: backend-independent rigid-body and character-controller APIs implemented internally with Jolt.
- `leisure::AudioSystem`: backend-independent audio API implemented with
  miniaudio, including streamed music, one-shot sounds, 2D/3D sources,
  listeners, fades, loops, and Master/Music/SFX/UI mixer buses.
- `leisure::ResourceManager`: loads textures, meshes, glTF models, procedural
  meshes, and environment maps. Configured search paths resolve relative game
  asset paths and normalized cache keys avoid duplicate loads for the same
  file. Environment maps are baked into IBL textures through the active RHI
  backend.
- `leisure::Terrain`: height-grid terrain mesh generation, height sampling,
  normal generation, and scene-node creation.
- `leisure::SerializationValue` / `leisure::SaveSystem`: versioned JSON save
  data with migrations, checksums, asynchronous I/O, temporary-file commits,
  and `.bak` recovery.
- `leisure::IRHI*`: backend-independent rendering hardware interface.
- RHI secondary graphics recording maps to D3D12 bundles, Vulkan secondary command buffers, and Metal parallel child render encoders; primary command buffers retain render-pass, barrier, timestamp, submission, and presentation ownership.

Current implementation flow:

1. `Engine::Initialize` creates enabled subsystems, the platform window, RHI device, swapchain, renderer, scene, and sync resources.
2. Examples create resources through `ResourceManager` and `IRenderer`.
3. Scene nodes store mesh/pipeline/texture/material handles and produce `DrawCall` data.
4. `Engine` creates a `RenderGraph`, applications add optional passes through
   `SetRenderGraphCallback`, and the renderer appends the main scene or
   post-processing passes.
5. Backend-specific objects are created through factory functions in `engine/src/rhi/rhi_factory.cpp`.
6. HDR environment maps are uploaded by `ResourceManager` and baked by the
   active RHI backend into irradiance, prefiltered specular, and BRDF LUT
   textures for PBR IBL.
7. Optional `ToolUI` rendering is owned by `Engine`; examples enable it through `EngineConfig::enable_tool_ui` and register `Engine::SetToolUICallback`.
8. Optional runtime overlay rendering is owned by `Engine`; applications enable it through `EngineConfig::enable_overlay_ui` and register `Engine::SetOverlayUICallback`.
9. Directional-shadow and physics examples add CSM depth passes through
   `CascadedShadowMap::AddRenderGraphPasses`. `SetPreRenderCallback` remains a
   legacy compatibility hook wrapped as an early graph pass.
10. Instanced draws bind `InstanceData` through the reflected `gInstanceData` storage buffer and use the RHI draw instance count.

Frame callback order is:

1. Begin the performance sample, start the active `ToolUI` backend frame, render the optional performance overlay, invoke `Engine::SetToolUICallback(ToolUI&)`, and finalize Tool UI draw data.
2. Invoke `Engine::SetUpdateCallback` for application simulation/state changes.
   `SetRenderCallback` is only a legacy alias; new examples and business code
   must use the update/component/render-graph boundaries directly.
3. Step physics when enabled, update the scene, and build immutable `RenderFrameData`.
4. Invoke `Engine::SetOverlayUICallback(OverlayUI&, RenderFrameData&)` so runtime HUD draw commands can use final per-frame camera data.
5. Wrap the optional legacy pre-render callback, then invoke
   `Engine::SetRenderGraphCallback` so application passes can declare texture dependencies.
6. Append and execute the main scene pass, deferred/forward passes, or the HDR
   post-processing chain.
7. Append late backbuffer overlay passes: runtime `OverlayUI` first, then `ToolUI`.
8. Present and finalize the performance sample.

## Editor Notes

The editor implementation plan is documented in
`editor/docs/EDITOR_IMPLEMENTATION_PLAN.md`. Treat it as the starting point
when implementing editor work.

Editor work is currently low priority. Prefer Engine architecture, runtime,
rendering, resource, and correctness work. Do not modify code under `editor/`
unless an Engine change causes an editor compile failure or another concrete
non-feature integration problem that must be fixed. Defer editor features,
workflow improvements, UI additions, and editor-only refactors until editor
development is explicitly reprioritized by the user.

Planned editor direction:

- Build and iterate on the standalone `leisure_editor` executable under
  `editor/`, gated by `LEISURE_BUILD_EDITOR`.
- Current editor work is parked at a buildable preview baseline: keep it
  compiling with `LEISURE_BUILD_EDITOR=ON` through a plain CMake build,
  keep `editor/docs/EDITOR_USER_GUIDE.md` current for practical usage, and
  avoid starting large editor feature slices while engine refactoring is the
  priority.
- Keep the first editor milestones small and runnable: application shell,
  fixed ToolUI panels, document model, hierarchy, inspector, save/load, then
  viewport, picking, gizmos, assets, and play mode.
- The initial M1 shell is implemented: it creates a default edit scene and
  draws ToolUI menu, hierarchy, inspector, viewport, console, and performance
  panels.
- The first M2 slice is implemented: `EditorDocument` is the scene edit/save
  source, `.lescene` files use `SaveSystem`, and `SceneRuntimeBridge` rebuilds
  the runtime `Scene` from document data.
- The editor has a snapshot-based undo/redo command stack. Creation, deletion,
  duplicate selection, Inspector property edits, `Parent Id` reparenting, and
  Hierarchy drag/drop reparenting should flow through commands.
  `EditorCommandStack::PushOrMerge` coalesces consecutive commands with the
  same merge key; the Transform Inspector uses it for Position/Rotation/Scale
  and Inspector drag/color edits for material factors, PhysicsBody numbers,
  Camera parameters, Light parameters, and Environment intensity use it so
  repeated numeric changes become one undo step until another command
  intervenes.
- The first M3 asset slice is implemented: `AssetDatabase` scans the editor
  `assets/` root, Asset Browser can refresh/search/select assets, and glTF/glb
  assets can create document entities saved by relative path and previewed
  through `SceneRuntimeBridge`. `leisure_editor_asset_database_tests` covers
  extension classification, scan results, directory parent recording,
  search/type/directory filtering, missing-root empty scans, and non-directory
  root errors.
- The first M3 asset-manifest slice is implemented: `EditorAssetManifest`
  stores a `.leassetmanifest` data file with stable generated GUIDs per
  scanned asset path, preserves existing GUIDs across rescans, removes missing
  assets, and roundtrips through `SaveSystem`. Asset refresh now loads,
  reconciles, and saves this manifest, and selected Asset Browser details show
  the asset GUID. Scene and material references still remain path-based until a
  later reference migration slice.
- The first M3 asset-import-settings slice is implemented:
  `EditorAssetImportSettingsCache` maintains a `.leimportsettings` file under
  the asset root, reconciles it with the current scan, preserves per-asset
  import settings across refreshes, and exposes editable Texture/glTF/
  Environment settings plus a reset-to-defaults action in selected Asset Browser
  details. Asset Browser preview/validation uses Texture sRGB settings and
  Environment cube-face size, while mipmap and glTF import flags remain cached
  metadata/validation summaries until a later import pipeline slice. Scene
  runtime loading is still unchanged.
- The second M3 render-component slice is implemented: the Create menu can add
  procedural Cube, Sphere, and Plane entities, and the MeshRenderer inspector
  edits procedural base color, roughness, and metallic values saved in
  `.lescene` and reflected into the runtime simple-color material preview.
  These pure material factors are incrementally synced to existing runtime
  materials when possible.
- The third M3 texture slice is implemented: Texture assets selected in Asset
  Browser can be applied to the selected procedural MeshRenderer as an albedo
  texture, saved as a relative `albedo_texture_path`, loaded through
  `RenderAssetManager::LoadTexture`, and sampled by `simple_color`.
- The fourth M3 environment slice is implemented: Environment assets selected
  in Asset Browser can be saved as scene-level environment settings, adjusted
  from the Viewport panel, and applied during runtime rebuild through
  `Engine::LoadEnvironmentMap` for IBL and optional skybox.
- The fifth M3 asset-browser slice is implemented: asset scanning records
  directories and parent directories, and Asset Browser can filter the asset
  list recursively through a ToolUI directory tree.
- The sixth M3 glTF-material slice is implemented: the glTF MeshRenderer
  inspector can enable Override Material and edit base color, roughness, and
  metallic values; `SceneRuntimeBridge` applies those factors to every generated
  glTF submesh material and disables albedo/metallic-roughness texture flags
  for that override. Active override factor edits are incrementally synced to
  existing runtime materials; toggling the override still rebuilds so original
  glTF materials can be restored.
- The seventh M3 asset-drag slice is implemented: `ToolUI` has backend-neutral
  drag/drop helpers, Asset Browser rows can start asset payload drags, and the
  Viewport window accepts those drops to create glTF entities, apply textures to
  the selected procedural mesh, or apply scene environments. `ToolUI` also has
  an item-level drag/drop target helper used by Hierarchy entity reparenting.
- The eighth M3 scene-asset slice is implemented: `.lescene` assets selected in
  Asset Browser or dropped on the Viewport request Load Scene through the M6
  dirty-scene Save First/Discard/Cancel flow.
- The ninth M3 resource-diagnostics slice is implemented: runtime rebuild
  failures for glTF assets, albedo textures, environment maps, and editor
  shaders now include requested paths, resolved paths, and ResourceManager
  search paths, with missing-file cases separated from loader/bake failures.
- The tenth M3 asset-details slice is implemented: `AssetDatabase` records
  size and last-write-time metadata, and Asset Browser selected-asset details
  show file status, size, modified time, folder, and absolute path.
- The eleventh M3 asset-reference diagnostics slice is implemented: Asset
  Browser collects current scene environment, glTF, and albedo texture
  references, shows reference issue counts, and displays reference source,
  usage, status, diagnostic, asset-root boundary status, and resolved path
  details. Reference statuses distinguish `available`, `missing`, and
  `outside asset root`.
- The twelfth M3 asset-reference indexing slice is implemented: scene asset
  references are resolved against the current `AssetDatabase` scan, with
  `indexed`, `not indexed`, and `type mismatch` diagnostics shown in Asset
  Browser so stale scans and wrong reference types count as reference issues.
- The thirteenth M3 asset-usage slice is implemented: selected assets in Asset
  Browser show current scene usage counts, issue counts, and source/usage
  details, providing a first lightweight dependency view from asset to scene
  references.
- The first M3 asset-dependency slice is implemented: asset refresh builds a
  first lightweight asset dependency graph from saved Material assets to their
  albedo Texture dependencies. Selected Material assets show dependency status
  and selected Texture assets show Material dependents, with indexed/missing/
  outside-root diagnostics and jump actions.
- The fourteenth M3 asset-usage-filter slice is implemented: Asset Browser can
  filter scanned assets by current scene usage (`All`, `Used`, `Unused`, and
  `Issues`) on top of search and directory filters.
- The M3 asset-sort slice is implemented: Asset Browser can sort the filtered
  asset list by Type/Path, Path, newest modified time, or largest file size
  through unit-tested `AssetDatabase` helpers.
- The M3 asset-type-filter UI slice is implemented: Asset Browser exposes
  All Types, Scene, glTF, Texture, Environment, Material, and Shader filters
  that combine with search, directory, usage, and sort controls.
- The M3 asset-directory-recursion slice is implemented: selecting a folder in
  Asset Browser exposes `Include Subfolders`, letting directory filtering switch
  between recursive results and direct children of the selected folder.
- The M3 asset-reset-view slice is implemented: Asset Browser shows `Reset View`
  when search, type, directory, recursion, usage, or sort state differs from the
  default, restoring the asset list while keeping the current selection.
- The fifteenth M3 asset-source-navigation slice is implemented: asset
  references retain source entity IDs, and Asset Browser usage/reference
  diagnostics can select the entity that owns a glTF or albedo texture
  reference.
- The sixteenth M3 scene-reference-filter slice is implemented: Asset Browser
  can filter the Scene References diagnostics list by `All`, `Issues`,
  `Missing`, `Outside Root`, `Not Indexed`, and `Type Mismatch`.
- The seventeenth M3 asset-reference-suggestion slice is implemented: asset
  reference diagnostics generate actionable suggestions for missing files,
  references outside the asset root, stale/unindexed scans, and type
  mismatches, and Asset Browser displays those suggestions in usage/reference
  details.
- The eighteenth M3 asset-reference-clear slice is implemented: Asset Browser
  diagnostics can clear scene environment references and MeshRenderer albedo
  texture references through undoable document edits; glTF model references are
  replaced explicitly by applying a selected glTF asset to the selected
  MeshRenderer.
- The nineteenth M3 asset-preview slice is implemented: selecting a Texture
  asset in Asset Browser loads a cached renderer texture handle through
  `RenderAssetManager`, displays a fitted ToolUI image preview using the
  texture's real size, and shows `ResourceManager` loader detail inline when
  preview creation fails.
- The twentieth M3 asset-validation slice is implemented: selected Texture,
  glTF, Environment, and Scene assets can be manually validated from Asset
  Browser; successful validation shows resource summaries, and loader or
  serializer failures show details without requiring a runtime scene rebuild or
  scene switch.
- The twenty-first M3 glTF-replacement slice is implemented: selected glTF
  assets can be applied to the currently selected MeshRenderer from Asset
  Browser, preserving the entity, Transform, hierarchy, and undo/redo flow
  while replacing the model reference and clearing procedural-only albedo
  texture references.
- The twenty-second M3 asset-table slice is implemented: `ToolUI` exposes a
  backend-neutral table API, and Asset Browser renders scanned assets as
  Type/Path/Size/Issues columns while preserving selection and drag/drop.
- The twenty-third M3 asset-scroll slice is implemented: `ToolUI` exposes a
  backend-neutral child-region API, and Asset Browser keeps the asset table and
  Scene References list in bounded scrollable regions.
- The twenty-fourth M3 asset-diagnostics-summary slice is implemented: Asset
  Browser shows a scene reference diagnostics summary for total references,
  total issues, missing files, outside-root paths, stale/unindexed files, and
  type mismatches, backed by reusable `asset_reference` summary data.
- The twenty-fifth M3 asset-diagnostics-repair slice is implemented: Asset
  Browser can batch-clear broken, directly clearable references for the active
  Scene References filter as one undoable document edit. The batch action only
  clears missing/outside-root scene environment and MeshRenderer albedo texture
  references; catalog-only not-indexed/type-mismatch issues are left for
  refresh, replacement, or targeted edits.
- The twenty-sixth M3 environment-preview slice is implemented: Asset Browser
  previews Environment assets as fitted 2D equirectangular source images through
  the same cached renderer texture path used for Texture assets, with
  `ResourceManager::GetLastError()` surfaced when preview loading fails.
- The twenty-seventh M3 glTF-preview slice is implemented: `ToolUI` exposes a
  backend-neutral `Canvas` item, and Asset Browser previews selected glTF assets
  by loading model metadata through `ResourceManager::LoadGLTF`, drawing a
  first-pass bounds wireframe, and showing mesh-instance/material/texture/node/
  animation counts plus bounds dimensions. Full shaded offscreen glTF thumbnails
  remain future work.
- The twenty-eighth M3 material-asset slice is implemented: `.lematerial` files
  are indexed as Material assets, `EditorMaterialAssetSerializer` stores base
  color, roughness, metallic, and an optional albedo texture path through
  `SaveSystem`, Asset Browser can preview/validate them, and selected material
  assets can be applied to the selected MeshRenderer as baked material factors.
  Procedural mesh materials also receive the albedo texture path; glTF mesh
  materials enable override and receive the scalar/color factors.
- The twenty-ninth M3 material-reference slice is implemented: MeshRenderer
  persists `material_asset_path` for applied material assets, Inspector shows
  and can clear the reference, manual material edits clear the reference to
  avoid stale live-link semantics, and Asset Browser usage/reference
  diagnostics, filters, source navigation, clear reference, and batch broken
  reference cleanup include Material asset references. Material assets remain
  baked factors rather than live-reloaded renderer materials.
- The thirtieth M3 material-reference action slice is implemented: Inspector
  Material Asset references can select their source asset in Asset Browser and
  manually reload the referenced `.lematerial` through an undoable scene edit.
  `ApplyMaterialAssetToMesh` centralizes procedural/glTF material apply
  semantics and is covered by editor material asset tests.
- The thirty-first M3 material-authoring slice is implemented: Inspector can
  save the selected MeshRenderer's current material factors as a new
  `.lematerial` under the project asset root's `materials/` folder, choose a
  unique safe filename, write the new `material_asset_path` through an
  undoable scene edit, refresh the asset scan, and select the saved asset in
  Asset Browser. `MaterialAssetFromMesh` and `BuildMaterialAssetFileName`
  cover the testable data extraction and filename behavior.
- The thirty-second M3 material-asset editing slice is implemented: Asset
  Browser can edit selected `.lematerial` assets in the Preview panel, track
  unsaved changes for name, base color, roughness, metallic, and albedo texture
  path, save the asset file in place, refresh asset metadata, and discard local
  edits by reloading the preview.
- The thirty-third M3 material-reference reload slice is implemented: Asset
  Browser can manually reload a selected `.lematerial` into every current-scene
  MeshRenderer whose `material_asset_path` references it through one undoable
  document edit. `ApplyMaterialAssetToDocumentMeshes` centralizes that batch
  procedural/glTF apply behavior; this is explicit sync, not automatic file
  watching/live reload.
- The thirty-fourth M3 material-texture drag slice is implemented: the Material
  asset Preview editor accepts Texture asset drag/drop on the albedo texture
  field, writes the dropped texture's relative path into the material draft,
  marks it dirty, and then relies on the existing save/reload actions.
- The thirty-fifth M3 material-albedo preview slice is implemented: Material
  asset Preview loads the current albedo texture path through
  `RenderAssetManager`, shows a fitted texture image and dimensions, and
  reports loader detail inline when the albedo preview fails.
- The thirty-sixth M3 material-validation-albedo slice is implemented:
  Material asset validation now loads referenced albedo textures, reports
  texture dimensions/channels on success, and marks validation invalid with
  loader detail when the referenced albedo cannot be loaded.
- The thirty-seventh M3 material-albedo reference action slice is implemented:
  Material asset Preview can clear the albedo texture draft and can jump-select
  the referenced Texture asset in Asset Browser when the Material draft has no
  unsaved edits.
- The thirty-eighth M3 material-creation slice is implemented: Asset Browser
  can create a default `.lematerial` directly in the selected asset folder, or
  in `materials/` when no folder is selected. The action uses the shared unique
  material filename helper, refreshes the asset scan, and selects the new
  Material asset for immediate editing.
- The thirty-ninth M3 texture-to-material slice is implemented: selected
  Texture assets can create a new `.lematerial` under `materials/` with the
  texture path prefilled as albedo, a material name derived from the texture
  filename, shared unique filename handling, scan refresh, and automatic
  selection of the new Material asset.
- The fortieth M3 material-save-sync slice is implemented: dirty Material
  asset Preview edits can use `Save and Reload Scene References` to save the
  `.lematerial` file and then explicitly reapply it to current-scene
  MeshRenderers that reference that material asset. Material references remain
  baked/explicit rather than live-watched.
- The forty-first M3 material-save-apply slice is implemented: dirty Material
  asset Preview edits can use `Save and Apply to Selection` to persist the
  `.lematerial` draft and apply the saved Material asset to the selected
  MeshRenderer. The regular `Apply Material to Selection` action now asks for
  save/discard first when the selected Material asset draft is dirty.
- The forty-second M3 material-save-validate slice is implemented: dirty
  Material asset Preview edits can use `Save and Validate Material` in the
  Validation area to persist the `.lematerial` draft before running
  material/albedo validation. Regular validation is blocked by a save/discard
  prompt while the selected Material draft is dirty.
- The forty-third M3 material-dirty-selection-guard slice is implemented:
  Asset Browser table selection, Scene Reference selection, and programmatic
  `SelectAssetInBrowser` jumps refuse to switch away from a dirty selected
  Material asset draft until the user saves or discards it, preventing silent
  loss of unsaved `.lematerial` edits.
- The forty-fourth M3 material-dirty-refresh-guard slice is implemented:
  Asset Browser manual `Refresh` refuses to rescan and reset previews while the
  selected Material asset draft is dirty, preserving unsaved `.lematerial`
  edits until the user saves or discards them. Internal refreshes after
  successful save/create flows still run normally.
- The forty-fifth M3 material-dirty-menu-refresh slice is implemented:
  Main-menu `Assets > Refresh Assets` reuses the same dirty Material guard as
  the Asset Browser toolbar refresh, so menu-driven rescans cannot silently
  discard unsaved `.lematerial` edits.
- The forty-sixth M3 asset-preview-cache slice is implemented: Asset Browser
  selected-asset previews use a small file-stamped in-memory cache for Texture,
  Environment, glTF, and Material preview load results. Successful preview
  metadata, applicable renderer texture handles, and loader failures are reused
  until the asset scan reports changed size or modified time.
- The forty-seventh M3 asset-preview-cache-invalidation slice is implemented:
  every editor path that writes a `.lematerial` file explicitly invalidates the
  matching Material preview cache entry before refreshing assets, so immediate
  same-second or same-size saves cannot keep stale material previews alive.
- The forty-eighth M3 asset-preview-cache-project slice is implemented:
  changing the current project or asset root clears the selected-asset preview
  cache alongside `ResourceManager` and `RenderAssetManager` caches, preventing
  identical relative asset paths in different projects from reusing old preview
  handles or metadata.
- The forty-ninth M3 asset-preview-cache-refresh slice is implemented:
  successful Asset Browser toolbar refreshes and main-menu
  `Assets > Refresh Assets` clear the selected-asset preview cache before
  resetting preview/validation state, so manual refreshes force preview reloads
  even when file size and timestamp are unchanged.
- The fiftieth M3 scene-asset-preview slice is implemented: selecting a
  `.lescene` asset in Asset Browser loads the scene document for preview only,
  without switching the current edit scene, and shows scene name, entity and
  visible counts, Mesh/Camera/Light/PhysicsBody counts, active camera,
  environment status, and backup recovery status.
- The latest M3 material-duplicate slice is implemented: selecting a Material
  asset in Asset Browser exposes `Duplicate Material`, which loads the saved
  `.lematerial`, derives a `Copy` material name, writes a unique file in the
  same folder, refreshes the asset scan, and selects the duplicate. The action
  is disabled in Play Mode and asks for save/discard while the selected
  Material draft is dirty.
- The latest M3 shader-asset-reflection slice is implemented: `IRenderer`
  exposes backend-agnostic `ReflectShaderLayout`, and Asset Browser Shader
  asset preview/validation uses the renderer's Slang reflection path for the
  `main` entry to show stage, push constant size, editable property count,
  texture count, and descriptor count. Editor code must not parse shader source
  text or include Slang API types.
- The latest M3 shader-layout-details slice is implemented: Shader asset
  Preview shows reflected property names/types/offsets/sizes, texture
  set/binding pairs, and descriptor type/dimension/set/binding/count details;
  Validation detail summarizes key reflected property/texture names. The pure
  preview/cache formatting path is covered by `leisure_editor_asset_preview_tests`.
- The latest M3 material-property-description slice is implemented: Material
  asset editable fields are described through backend-neutral descriptors for
  Name, Base Color, Roughness, Metallic, and Albedo Texture, including schema
  keys, property types, and numeric ranges. Asset Browser Material Preview
  displays those descriptors, and `leisure_editor_material_asset_tests` covers
  the descriptor helpers.
- The latest M3 viewport-drop-decision slice is implemented: Viewport asset
  drop routing now goes through the test-covered `editor_viewport_drop` helper
  for glTF, Texture, Material, Environment, and Scene assets. Drops reuse the
  dirty Material draft guard before changing the selected asset or applying
  on-disk material data, preventing unsaved `.lematerial` edits from being
  bypassed by drag/drop.
- The first M4 viewport slice is implemented: `ToolUI` can display renderer
  `TextureHandle` images and reports content-region availability, ToolUI late
  graph passes declare those texture reads, and the editor Viewport panel
  renders the scene into resizable color/depth render textures before drawing
  the color texture in the panel.
- The second M4 viewport-input slice is implemented: `ToolUI` exposes current
  window focus, item hover/rect, and mouse-position queries; the editor tracks
  the viewport image rect/UV and supports editor-camera orbit, pan, zoom, and
  keyboard movement through `InputSystem` while avoiding unrelated ToolUI
  capture.
- The third M4 picking slice is implemented: viewport left-click builds a
  world-space ray from the editor camera and viewport UV, intersects visible
  editor mesh entities against document-side approximate bounding spheres, and
  updates `selected_entity_id_` so Hierarchy and Inspector follow the pick.
- The fourth M4 picking slice is implemented: editor-side mesh local bounds
  now drive viewport CPU picking through ray/AABB tests; procedural meshes use
  generator-matched AABBs, and glTF entities use ResourceManager-computed model
  AABBs when available before falling back to the conservative glTF box.
- The fifth M4 viewport-navigation slice is implemented: the View menu and
  Viewport panel expose `Frame Selection`, which fits the editor orbit camera
  to the selected mesh world bounds using current viewport aspect and camera
  FOV.
- The sixth M4 translate-gizmo interaction slice is implemented: editor-only
  transform/gizmo helpers support X/Y/Z axis picking from viewport rays;
  dragging a selected entity moves it along world axes, refreshes the runtime
  preview during the drag, and commits one undoable `Translate Gizmo` command
  on mouse release.
- The seventh M4 translate-gizmo visual slice is implemented: `ToolUI` exposes
  backend-neutral 2D line/circle drawing, and the Viewport overlays projected
  translate gizmo axes and endpoint handles on the render texture image with
  hover/drag highlighting.
- The eighth M4 translate-gizmo picking slice is implemented: hover and
  mouse-down hit testing now use pixel distances against the same projected
  screen-space axis segments that the Viewport draws, so picking matches the
  visible fixed-size axis and endpoint handles.
- The ninth M4 translate-gizmo clipping slice is implemented: projected
  translate axes can extend beyond the Viewport image, then get clipped to the
  image rect before both drawing and hit testing so partially offscreen axes
  remain visible and clickable.
- The tenth M4 translate-gizmo threshold slice is implemented: mouse-down on a
  translate axis creates a pending gizmo action, but Transform edits and undo
  capture only begin after the mouse moves past a small screen-space drag
  threshold.
- The eleventh M4 viewport item-state slice is implemented: `ToolUI` exposes
  backend-neutral item active/clicked queries, and the editor Viewport image
  registers a stable interactive item id so selection, gizmo starts, and
  camera drag starts are owned by the Viewport image instead of raw window
  hover alone.
- The second M6 editor-interaction slice is implemented: keyboard shortcuts
  now invoke New/Load/Save Scene, Undo/Redo, Duplicate/Delete Selection, and
  Frame Selection when ToolUI is not capturing text; Ctrl/Cmd also suppresses
  viewport WASD camera navigation for that frame.
- The third M6 hierarchy-context slice is implemented: `ToolUI` exposes
  backend-neutral context-popup helpers, and Hierarchy `Scene Root` plus
  entity rows have right-click menus that reuse the existing create,
  duplicate, delete, frame-selection, and command-stack paths.
- The fourth M6 dirty-action-modal slice is implemented: `ToolUI` exposes
  backend-neutral modal popup helpers, and dirty-scene Save First/Discard/Cancel
  decisions are shown in a global modal instead of relying on the Project panel
  being visible.
- The fifth M6 inspector-section slice is implemented: `ToolUI` exposes a
  backend-neutral collapsible header API, and edit-mode Inspector fields are
  grouped into Entity, Transform, MeshRenderer, PhysicsBody, CameraComponent,
  and LightComponent collapsible sections.
- The sixth M6 layer-mask inspector slice is implemented: `ToolUI` exposes a
  backend-neutral integer input API, `EditorDocument` has a layer-mask setter,
  and edit-mode Inspector can change selected entity layer masks through the
  incremental runtime basics sync path.
- The seventh M6 component-editing slice is implemented: `EditorDocument`
  exposes Mesh/PhysicsBody/Camera/Light component add/remove and whole-component
  setter helpers, and edit-mode Inspector can add/remove those components and
  write their known fields through the document boundary; component structure
  changes rebuild the runtime preview, deleting the active scene camera
  component clears `active_camera`, Create menu procedural mesh/light/camera
  paths use the add-component helpers, and Asset Browser glTF/texture
  operations plus the light direction gizmo also use component helpers for
  document writes.
- The eighth M6 inspector-drag-control slice is implemented: `ToolUI` exposes
  backend-neutral `DragFloat` and `DragFloat3`, and edit-mode Inspector plus
  Material asset Preview/Editor use them for high-frequency Transform,
  material, PhysicsBody, Camera, Light, and Environment intensity editing while
  preserving existing clamp, undo/redo, incremental runtime sync, and rebuild
  paths.
- The ninth M6 inspector-drag-undo slice is implemented: Inspector drag/color
  edits for MeshRenderer material factors, PhysicsBody numeric settings,
  Camera parameters, Light color/intensity/position/direction/range, and
  Environment intensity now pass stable merge keys to
  `EditorCommandStack::PushOrMerge`, so one continuous field drag becomes one
  undo step while structural edits remain separate commands.
- The tenth M6 disabled-control slice is implemented: `ToolUI` exposes
  backend-neutral disabled scopes, and the editor uses them to keep unavailable
  Play Mode, dirty Material, and scene-camera-lock actions visible but
  non-interactive while preserving the existing explanatory status text.
- The eleventh M6 tooltip-control slice is implemented: `ToolUI` exposes a
  backend-neutral item tooltip helper, and disabled editor controls use it to
  explain Play Mode locks, dirty Material guards, clean Material no-op states,
  and scene camera preview constraints on hover.
- The twelfth M6 editor-user-guide slice is implemented:
  `editor/docs/EDITOR_USER_GUIDE.md` documents build/run/test commands,
  project and scene workflow, viewport interactions, asset and Material asset
  authoring, Play Mode behavior, diagnostics, and current limitations.
- The thirteenth M6 transform-test slice is implemented:
  `leisure_editor_transform_tests` covers editor transform matrix composition,
  parent/world-local position conversion, camera-to-local transform conversion,
  and viewport picking-ray construction without requiring a graphics runtime.
- The fourteenth M6 console-log slice is implemented: the editor Console uses
  `EditorLogBuffer` for a capped log buffer, can search, filter Info/Warn/Error
  levels, clear entries, and show filtered counts; `leisure_editor_log_tests`
  covers capacity trimming, clear, level filters, and case-insensitive search.
- The fifteenth M6 help-status slice is implemented: Help shows a current editor
  status summary through `editor_status`, including project, scene, mode,
  document dirty state, dirty Material draft path, entity/component counts,
  active camera, and environment state; `leisure_editor_play_session_tests`
  covers summary and fallback data.
- The sixteenth M6 close-policy slice is implemented: OS window close routing
  uses `DecideEditorCloseAction` so Play Mode stop, pending Save First modal
  display, dirty Material draft protection, dirty Exit requests, and clean close
  are covered by `leisure_editor_project_action_tests`.
- The seventeenth M6 material-draft-action slice is implemented: Material asset
  dirty-draft gates for apply, albedo selection, save/discard, reload
  references, validation, and new-material creation share
  `DecideMaterialAssetDraftAction`; `leisure_editor_material_asset_tests` covers
  clean, dirty, save-only, Play Mode + dirty priority decisions, and dirty draft
  messages. New/Open Project, New/Load Scene, Exit, pending Save First
  confirmation, and OS close also block while a Material draft is dirty.
- The first M5 lights/camera inspector slice is implemented: the Create menu
  can add Ambient, Directional, Point, Spot, and Area Light entities;
  LightComponent inspector edits type, color, intensity, and type-specific
  position/direction/range fields; CameraComponent inspector edits FOV,
  near plane, and far plane, and `Use As Preview Camera` can sync a camera
  entity's world position/direction and camera parameters into the editor
  viewport camera.
- The second M5 physics-preview slice is implemented: `EditorDocument` has a
  serializable PhysicsBody component, the procedural MeshRenderer inspector can
  add/remove/edit rigid-body shape and material parameters, and the Viewport
  `Physics Preview` toggle asks `SceneRuntimeBridge` to create/destroy runtime
  `PhysicsWorld` bodies while preserving document transforms as the edit source.
  `SceneRuntimeBridge` maps editor entity IDs to runtime `PhysicsBodyHandle`s
  so Play/Paused Inspector can show body validity, transform, and linear
  velocity.
  The first version is intended for procedural mesh validation; glTF physics
  preview should wait until scene-node transform parenting is tightened.
- The third M5 scene-camera slice is implemented: `EditorDocument` persists an
  `active_camera` scene-camera slot, CameraComponent inspector can set or clear
  it, Hierarchy marks the active scene camera, and the Viewport can lock preview
  to that camera while keeping picking enabled and editor camera movement
  paused.
- The fourth M5 camera-authoring slice is implemented: CameraComponent
  inspector can `Match To Viewport Camera`, writing the current viewport/editor
  camera position, orientation, FOV, near plane, and far plane back to the
  selected camera entity through the command stack.
- The fifth M5 camera-visualization slice is implemented: the editor Viewport
  overlays editor-only frustum lines and origin handles for visible
  CameraComponent entities, highlighting the active scene camera and the
  selected camera.
- The sixth M5 camera-picking slice is implemented: Viewport clicks can select
  visible CameraComponent entities through the same screen-space frustum lines
  and origin handles used by the camera overlay, with hover highlighting.
- The seventh M5 camera-gizmo drag slice is implemented: dragging a visible
  camera origin handle moves the CameraComponent entity on the editor-camera
  view plane, refreshes the runtime preview during the drag, and commits a
  single `Move Camera Gizmo` undo command on mouse release.
- The eighth M5 light-visualization slice is implemented: the editor Viewport
  overlays editor-only light origin markers plus directional/range hints for
  visible LightComponent entities, supports hover and click selection for those
  overlays, and tests camera overlays before light overlays before mesh picking.
- The ninth M5 light-transform slice is implemented: point, spot, and area
  light positions are derived from the entity world Transform; Light Position
  Inspector edits write back to Transform, translate gizmo/reparent operations
  refresh serialized `light.position`, and runtime light submission uses the
  node world position.
- The tenth M5 preview-stats slice is implemented: the Performance panel shows
  editor entity/component counts, runtime bridge node count, and physics body
  count in addition to RHI/FPS/frame/draw/triangle/UI stats.
- The eleventh M5 light-gizmo drag slice is implemented: dragging a visible
  point/spot/area light origin marker moves the LightComponent entity on the
  editor-camera view plane, refreshes the runtime preview during the drag, and
  commits a single `Move Light Gizmo` undo command on mouse release.
- The twelfth M5 light-direction-gizmo slice is implemented: dragging the
  direction handle on directional, spot, or area light overlays updates
  `light.direction`, refreshes the runtime preview during the drag, and commits
  a single `Aim Light Gizmo` undo command on mouse release.
- The thirteenth M5 camera-aim-gizmo slice is implemented: dragging the camera
  frustum aim handle rotates the CameraComponent entity toward the dragged
  world point, refreshes the runtime preview during the drag, and commits a
  single `Aim Camera Gizmo` undo command on mouse release.
- The fourteenth M5 camera-projection slice is implemented: CameraComponent
  authoring supports Perspective and Orthographic projection, persists
  orthographic size, syncs projection settings into runtime CameraComponent
  config, and draws orthographic camera overlays as view boxes.
- The first M6 project-workflow slice is implemented: the Project panel edits
  project root and scene path, supports New/Open Project, Save Scene As, Load
  Scene Path, and a persistent recent projects list stored in the user config
  `editor_settings.json`. `.leisureproject` files are implemented via
  `SaveSystem`; New Project writes one, and Open Project accepts either a
  project root or the `.leisureproject` file path. Recent project entries are
  normalized to project roots, de-duplicated, moved to the front when reopened,
  removable through shared `editor_project` helpers, capped, and persisted
  through `EditorSettingsSerializer`; settings save/load and invalid-payload
  failures include target path, parent state, backup presence, and
  settings-specific recovery suggestions. File menu project workflow entries
  include New/Open Project, Open Recent, Load Scene Path, and Save Scene As, and
  the Project panel can forget or clear recent project entries. Project root plus
  `.leisureproject` `asset_root`, `startup_scene`, and `editor.last_open_scene`
  update the editor asset root, the `game` ResourceLocator mount,
  RenderAssetManager cache, asset scan, and current scene path. New Scene, Load
  Scene, New/Open Project, menu Exit, and OS window close now run through a
  dirty-scene Save First/Discard/Cancel flow backed by `ProjectActionGuard` and
  shown through a global ToolUI modal. OS close uses
  `Engine::SetCloseRequestCallback` so the editor can cancel the close request.
  OS close priority is tested through `DecideEditorCloseAction`: Play Mode stops
  first, an existing Save First modal is resurfaced, dirty Material drafts block
  next, dirty scenes request Exit, and clean sessions close immediately.
  Material asset dirty-draft action gating is centralized through
  `DecideMaterialAssetDraftAction` and covered by material asset tests; project,
  scene, and close flows also surface the dirty draft guard before clearing asset
  preview state.
  Help shows a current editor status summary through `editor_status` instead of
  hard-coded milestone text, including dirty Material draft visibility.
  `LEISURE_BUILD_TESTS` adds `leisure_editor_serialization_tests` for
  `.leisureproject` and `.lescene` roundtrips plus project path utility,
  Recent Projects/settings coverage, recent-entry removal, and settings
  diagnostics. `leisure_editor_play_session_tests` also covers Help status
  summary data, and `leisure_editor_project_action_tests` for dirty action
  deferral, cancel, and save-failure restoration. `leisure_editor_document_tests`
  covers default document entities, parent validation, reparent cycle
  prevention, subtree deletion, duplicate subtree ID/parent remapping, and
  command-stack undo/redo snapshot restoration. `leisure_editor_asset_database_tests`
  covers Asset Browser scan and filter behavior, and
  `leisure_editor_asset_manifest_tests` covers `.leassetmanifest` GUID
  reconcile, disk sync, invalid-payload regeneration, and roundtrip behavior.
  `leisure_editor_asset_import_settings_tests` covers `.leimportsettings`
  defaults, edit preservation, disk sync, invalid-payload regeneration, and
  effective-settings fallback plus reset-to-defaults behavior.
  The Project panel shows the
  latest project/scene file operation status, including save/load errors and
  backup recovery. Project and Scene serializers enrich save/load failures with
  target path, parent state, backup presence, and actionable suggestions.
  First-pass resource path diagnostics are implemented; `ResourceManager` now
  exposes the most recent loader error, and invalid glTF/albedo runtime rebuild
  failures include that loader detail alongside requested/resolved path
  diagnostics. Asset Browser now also shows a scene reference diagnostics
  summary; broader non-rendering editor test coverage is still pending.
- The first Play Mode slice is implemented: `EditorPlaySession` stores the
  edit `EditorDocument` snapshot on Play and restores it on Stop; the Run menu
  exposes Play/Stop; Play rebuilds runtime preview with physics bodies enabled;
  Inspector becomes read-only and document mutation paths are blocked until
  returning to Edit mode. `leisure_editor_play_session_tests` covers snapshot
  begin/stop/cancel behavior.
- The second Play Mode slice is implemented: Run > Pause/Resume toggles the
  new backend-neutral Engine physics pause flag, and Run > Step Physics issues
  one fixed physics step while paused. This currently pauses physics stepping,
  not future script/audio/game-time systems.
- The third Play Mode slice is implemented: Play/Paused Inspector remains
  read-only but shows document Transform plus the selected runtime `SceneNode`
  local/world Transform via `SceneRuntimeBridge::ResolveNode`, plus runtime
  MeshRenderer, CameraComponent, LightComponent, and PhysicsBody summaries when
  present.
  This is inspection only and must not write runtime values back into
  `EditorDocument`.
- Runtime `SceneNode::AddChild` now syncs the child `Transform` parent,
  `RemoveChild` clears it, and `DetachChild` / `Scene::DetachNode` preserve
  node ownership for runtime reparenting. `leisure_scene_node_hierarchy_tests`
  covers child world transform inheritance, removal, detach, and reparenting.
- `SceneRuntimeBridge::SyncEntityBasics` incrementally syncs runtime node name,
  visibility, layer, and Transform for Inspector basics and translate-gizmo
  drags; when physics preview has created runtime bodies, Transform sync also
  updates mapped `PhysicsBodyHandle` transforms recursively for the edited
  subtree. Inspector MeshRenderer/PhysicsBody/Camera/Light field edits, Create
  menu component creation, Asset Browser MeshRenderer asset operations,
  albedo-reference clears, and the light direction gizmo write through
  `EditorDocument` component helpers before incremental sync or rebuild.
  `SyncEntityCamera` and `SyncEntityLight` incrementally sync existing
  CameraComponent and LightComponent parameters.
  `SyncEntityMeshMaterial`
  incrementally syncs procedural material factors and active glTF override
  factors on existing runtime materials. `SyncEntityParent` incrementally
  moves existing runtime nodes for Inspector `Parent Id` edits and Hierarchy
  drag/drop reparenting, including recursive physics body transform refresh.
  Transform Inspector Position/Rotation/Scale edits plus MeshRenderer material
  factors, Camera/Light parameters, PhysicsBody numeric settings, and
  Environment intensity use command-stack merge keys while retaining their
  existing incremental runtime sync or rebuild paths.
  Create/delete/duplicate edits, mesh resources, texture bindings, glTF
  override toggles, PhysicsBody parameter changes, scene-level settings, and
  assets still rebuild the runtime scene.
- Use an editor-owned `EditorDocument` with stable entity IDs as the source of
  saved scene data. Do not serialize runtime `SceneNode*`, renderer handles, RHI
  objects, or backend-native handles.
- `.lescene` files currently write scene schema v2 through `SceneSerializer`.
  The registered v1-to-v2 migration maps legacy `transform.rotation` arrays to
  `rotation_euler`; future serialized field changes should bump the schema and
  register focused migrations in `SceneSerializer`.
- `EditorEntity::editor_metadata` provides the first editor-only per-entity
  string key/value metadata path. Mutate it through
  `EditorDocument::SetEntityEditorMetadata` and
  `ClearEntityEditorMetadata`; it roundtrips through `.lescene` but must not be
  mirrored into runtime `SceneNode` state.
- The Entity Inspector exposes `Editor Note`, stored as
  `editor_metadata["editor.note"]`, and the Inspector `Metadata` section can
  add, edit, and remove custom string metadata keys. Use
  `ApplyEditorDocumentEdit` for editor-only document changes that should enter
  undo/redo without syncing or rebuilding the runtime scene.
- Synchronize editor documents into the runtime `Scene` through an explicit
  bridge layer. Runtime `Scene` remains the preview/execution representation,
  not the authoritative on-disk document.
- Store project and scene asset references as normalized paths relative to the
  editor project root for now. `EditorAssetManifest` maintains the
  `.leassetmanifest` GUID data layer during asset refresh and exposes selected
  asset GUIDs in Asset Browser details, but scene/material references have not
  migrated to GUIDs yet.
- Route editor UI through `leisure::ToolUI`. If editor work needs generic
  widgets such as menus, tree nodes, selectables, input text, popups, drag/drop,
  tables, or image display, extend the backend-independent `ToolUI` API instead
  of including Dear ImGui in editor panels.
- Keep editor-only services under `editor/` unless they are clearly reusable
  engine features. Promote capabilities to `engine/include/leisure/...` only
  when the API is runtime-safe and backend-agnostic.

## UI Boundary Rules

- Application and example code must use `leisure::ToolUI` for development
  controls and `leisure::OverlayUI` for runtime HUD drawing; do not include
  `<imgui.h>` or call `ImGui::*`.
- Keep public UI types in `engine/include/leisure/ui/` free of Dear ImGui, GLFW, Vulkan, Metal, and D3D12 types.
- Keep backend lifecycle and rendering interfaces internal under `engine/src/ui/`.
- Extend the common `ToolUI` interface when an example needs a reusable tool widget capability. Do not leak `ImVec*`, `ImGuiCond`, flags, draw data, or native backend handles.
- Extend `OverlayUI` for reusable runtime HUD primitives such as panels,
  progress bars, labels, images, and world-space annotations. Keep it as a
  rendering API; input hit testing and menu state belong in game/application code until a formal runtime widget system exists.
- `leisure_imgui` is a private implementation dependency of `leisure_engine`.
- Use `ToolUI::WantsKeyboardCapture` and `ToolUI::WantsMouseCapture` before application input handling when UI capture matters.
- Shared tool overlays should use `ToolUI` window position/size and display-dimension APIs rather than backend calls.
- Runtime overlays should use `OverlayUI::GetDisplaySize`,
  `OverlayUI::GetDPIScale`, and per-widget sizes, padding, line thickness, and
  text styles. There is no global runtime overlay scale setting yet.
- Runtime overlay rows/columns should use `OverlayUI::LinearLayout` or
  `OverlayUI::FlowLayout` with measured item sizes instead of fixed x/y offsets
  when text, language, or DPI can change. Use `OverlayUI::GetSafeArea`,
  `OverlayUI::ReserveArea`, `OverlayUI::TextFitted`, `OverlayUI::TextWrapped`,
  and `OverlayUI::LabelWrapped` to keep HUD bands, labels, and localized text
  from overlapping.
- Runtime overlay UI and ToolUI text are UTF-8. Use engine localization keys
  for multilingual text, and use `EngineConfig::ui_font_paths` when an
  application needs to ship or force a specific UI font. The engine may fall
  back to system CJK-capable fonts during development and to the built-in ASCII
  overlay bitmap font only when no usable TrueType/OpenType font is found.

## Physics Boundary Rules

- Public headers and examples must not include Jolt headers or expose `JPH::*` types.
- Put backend-independent shapes, body descriptors, handles, world settings, and controller settings under `engine/include/leisure/physics/`.
- Keep Jolt initialization, layers, body IDs, jobs, shapes, and character implementation under `engine/src/physics/backend/jolt/`.
- Scene-node synchronization belongs in the physics wrapper; application code should not copy Jolt transforms directly.
- Keep visual geometry slightly inside contact geometry where coincident surfaces would produce depth fighting.
- Destroy physics helpers while the engine renderer/scene dependencies they reference are still alive.

## RHI Boundary Rules

Preserve backend extensibility. Public headers and user-facing APIs must not expose concrete graphics APIs such as Vulkan, Metal, or D3D12 types.

Preferred:

- Add or extend abstract RHI interfaces in `engine/include/leisure/rhi/`.
- Put Vulkan-specific implementation in `engine/src/rhi/backend/vulkan/`.
- Use factory functions and `LEISURE_RHI_*` compile definitions to select backend implementations.
- Keep backend-specific includes out of `engine/include/leisure/`.
- Keep graphics and compute pipeline binding explicit through `RHIPipelineBindPoint`.
- Represent synchronization through RHI commands such as `ComputeMemoryBarrier`; do not expose Vulkan pipeline-stage or access-mask values in public APIs.
- Keep RenderGraph resource declarations backend-independent. Image layout
  transitions belong in the RHI command implementation.

Avoid:

- Adding `#include <vulkan/...>` or Vulkan typedefs to public headers.
- Adding user-facing APIs that require `Vk*`, `MTL*`, `ID3D12*`, or backend-specific enum values.
- Solving new renderer features only inside the Vulkan backend when an abstract RHI concept is needed.

Current public RHI APIs still contain some `void*` native handles and some integer fields that map to Vulkan concepts. Treat these as existing technical debt, not a pattern to expand casually. When adding new API, prefer strongly named engine enums, descriptors, and opaque handles.

## Coding Guidelines

- Use Google C++ Style for new C++ code unless nearby code has an established local convention that should be preserved.
- Follow the existing namespace: `leisure`.
- Keep public headers in `engine/include/leisure/...`.
- Keep implementation-only headers in `engine/src/...`.
- The engine is in a rapid iteration period with no formal production users. Do not preserve API compatibility for its own sake; even public APIs may be deleted or changed when that produces the best long-term design.
- Prefer explicit ownership: values, `std::unique_ptr`, manager-owned pools, handles, and non-owning `T*`/`T&`. Use `std::shared_ptr` only for true shared ownership or deliberate async lifetime pinning, not as the default resource model.
- Run `python3 tools/check_shared_ptr_allowlist.py` after ownership-related changes; new `std::shared_ptr`/`std::weak_ptr` usage should be reviewed and added to the allowlist only with a concrete lifetime reason.
- Use `spdlog` for logging.
- Use `glm` for math. `GLM_FORCE_DEPTH_ZERO_TO_ONE=1` is defined by the engine target and propagated to examples.
- Destroy renderer-owned handles and call helper cleanup methods before `Engine` is destroyed. `CascadedShadowMap::Cleanup` requires its renderer to still be alive.
- Call `GPUSkinningPalette::Cleanup` before its renderer is destroyed.
- Call `PostProcessing::Cleanup` before its renderer is destroyed.
- Keep changes scoped. Do not refactor unrelated systems while implementing a feature or fix.
- Do not reformat unrelated existing code just to make it match Google C++ Style.
- Do not edit vendored code in `third_party/` unless the task explicitly requires it.
- There is no project-wide `.clang-format` yet; match surrounding formatting style.

## Shader Guidelines

- Author engine-owned shaders in Slang (`.slang`) under `engine/shaders/`.
  Put application/example shaders under that application's asset root, never
  in the engine shader package.
- Keep engine-provided post-process shaders together under
  `engine/shaders/post_processing/`.
- Generated SPIR-V files (`.spv`) are currently checked in next to sources.
- Most shaders use `main` as the entry point.
- Keep shader-side layouts synchronized with C++ push constant and descriptor structs. Several renderer structs have `static_assert` size checks for this reason.
- Shader layout discovery is Slang-reflection only. Do not add source parser or regex fallback logic.
- Custom shaders may use arbitrary user material push constant fields. The renderer auto-fills built-in push constant names when present: `modelMatrix`, `viewProjMatrix`, `inverseViewProjMatrix`, `cameraPos`, `lightDir`, `lightColor`, `lightIntensity`, `ambientColor`, `iblIntensity`, and `useIBL`. Material parameters with matching names override or fill remaining fields.
- Compute shaders use the same Slang reflection path. Storage/uniform buffers are bound by reflected parameter name through `MaterialParameters::SetBuffer`.
- Compute dispatch currently supports reflected descriptor resources and push constants through `MaterialParameters`. Record dependent GPU work after the dispatch so the RHI compute memory barrier can make shader writes visible.
- Built-in texture descriptor names currently recognized by renderer frame/environment state are: `gIrradianceMap`, `gPrefilteredMap`, `gBRDFLUT`, and `gSkyboxMap` / `gSkybox` / `gEnvironmentMap`. User materials can bind any reflected texture name explicitly.
- Current built-in shader conventions use descriptor set `0`; PBR binds material textures at bindings `0` through `4`, IBL textures at `5` through `7`, and the skybox cubemap at binding `0` for the skybox pipeline. Prefer explicit `[[vk::binding(binding, set)]]` annotations in Slang.
- Physics PBR additionally binds the CSM depth array and data buffer by the reflected names `gShadowMap` and `gShadowData`.
- Instanced shaders consume `InstanceData` through the reflected storage-buffer name `gInstanceData`.
- Skinned vertices carry `JOINTS` and `WEIGHTS` at locations `5` and `6`. Built-in PBR and Blinn-Phong vertex shaders read joint matrices from the reflected `gJointMatrices` storage buffer.
- PBR fragment output should remain linear when rendering to an sRGB attachment; do not add manual gamma correction unless the render target format changes.
- HDR scene and intermediate post-process render textures use linear
  `R16G16B16A16_SFLOAT`. Tone mapping/presentation is last; shaders writing to
  the sRGB swapchain must still output linear values.
- Custom post-process fragment shaders sample the previous stage through the
  reflected `gSource` texture and should preserve linear color unless they are
  explicitly the presentation pass.
- IBL generation shaders should keep cube-face direction reconstruction in fragment shader paths so they work with the fullscreen-triangle bake pipeline.
- Remember that shader output is Vulkan/SPIR-V today, but the source language choice should support future backend expansion.
- Keep Slang headers, COM pointers, sessions, reflection objects, resource
  shapes, and compiler invocation helpers private to engine implementation
  files. Public headers and examples must not expose `slang::*`, `Slang::*`,
  or `Slang*` API types.
- `ShaderCompiler` is an internal renderer helper. It compiles dynamic variants
  with a process-shared Slang library session and never launches an external
  compiler. The CMake-selected `slangc` path is build-time only for deterministic
  offline shader artifacts.

## Examples

Examples are development validation programs, not polished engine API samples yet.

- `examples/primitives` validates procedural mesh generation, including Capsule, and Blinn-Phong rendering.
- `examples/gltf_demo` validates glTF loading, PBR material data, texture binding, orbit camera input, and GPU-baked diffuse irradiance plus specular IBL using `DamagedHelmet.glb`.
- `examples/resource_test` validates resource-related behavior.
- `examples/directional_shadow` validates 1-4 directional shadow cascades, stable split fitting, depth texture arrays, 3x3 PCF, compute dispatch, and `ToolUI` controls.
- `examples/animation_demo` validates callback-driven CPU animation, glTF animation channels and skins, per-frame GPU joint palettes, PBR/Blinn-Phong skinning, and `ToolUI` controls using `Fox.glb`.
- `examples/physics/physics_falling` validates Jolt rigid bodies, PBR/IBL, CSM shadows, and performance statistics.
- `examples/physics/physics_character` validates the capsule character controller, uneven terrain, bridges, PBR/IBL, CSM shadows, and camera follow.
- `examples/instancing` validates dynamic per-frame instance buffers and one draw call for hundreds of instances.
- `examples/render_texture` validates offscreen color/depth rendering and
  sampling the result as a normal material texture.
- `examples/post_processing` validates bloom, custom post processing,
  vignette, tone mapping, effect ordering, and `ToolUI` parameters.
- `examples/runtime_overlay` validates runtime `OverlayUI` panels, labels,
  progress bars, screen/world lines, and world-space labels.
- `examples/frustum_culling` validates scene culling with development controls.
- `examples/forward_plus_lights` validates Forward+ local-light culling,
  point/spot/area light data, and local shadows.
- `examples/deferred_rendering` validates deferred geometry and lighting passes.
- `examples/terrain` validates height-grid terrain creation and sampling.
- `examples/audio_demo` validates miniaudio-backed playback, mixer buses, and
  audio debug controls.
- `examples/serialization_demo` validates save data, migrations, checksums,
  asynchronous writes, and backup recovery.

Some examples currently use local absolute paths and direct GLFW input. That is acceptable as current development scaffolding, but do not let those assumptions leak into engine public APIs.

## Known State And Priorities

- D3D12, Vulkan, and Metal are working RHI backends. Windows/D3D12 is the
  primary development and validation target; Linux and macOS native work is
  deferred until a later platform pass unless explicitly requested.
- Continue designing rendering APIs around abstract RHI concepts even while
  prioritizing D3D12 implementation work.
- Primitive rendering is implemented for quad, sphere, capsule, cylinder, cube, icosphere, cone, and related meshes.
- Jolt rigid bodies and `CharacterVirtual`-based capsule character control are integrated behind the public physics wrapper.
- Instanced rendering supports per-instance transforms/colors through backend-independent renderer and scene APIs.
- Performance statistics can be enabled through `EngineConfig::enable_performance_stats`; the shared overlay automatically enables `ToolUI`.
- glTF loading and PBR material rendering exist, including GPU-baked diffuse
  irradiance and specular IBL in the active RHI backend.
- Compute pipelines, reflected storage-buffer binding, dispatch, and compute
  memory barriers are implemented by the renderer and current RHI backends.
- `ToolUI` is the user-facing development/tooling UI API. Dear ImGui 1.92.6 is the current private backend and can be enabled per `Engine` instance.
- `OverlayUI` is the user-facing runtime HUD drawing API. It renders after the
  scene/post-processing path and before Tool UI, and currently supports per-widget sizing rather than a global scale setting.
- glTF loading includes node hierarchies, mesh instances, joint/weight attributes, skins, inverse bind matrices, and translation/rotation/scale animation channels.
- CPU `PropertyAnimator`, glTF `SkeletalAnimator`, and per-frame `GPUSkinningPalette` support the current animation workflow.
- Directional-light CSM supports 1-4 cascades, stable texel-snapped projections, depth texture arrays, configurable bias, 3x3 PCF, and cascade visualization.
- RenderGraph orders declared texture hazards and now composes shadow, scene,
  Render Texture, post-processing, and presentation passes.
- Post processing uses linear HDR intermediates and supports bloom, vignette,
  optional Reinhard/ACES tone mapping, and user fragment-shader effects.
- IBL in `examples/gltf_demo` is expected to render correctly for `DamagedHelmet.glb`; regressions should be checked against C++ texture binding, Slang shader layouts, color-space handling, and generated `.spv` files.
- CSM regressions should be checked against camera-depth split selection, depth-array layer transitions, front-face culling in the shadow pass, and per-frame shadow uniform buffers.
- Renderer/resource APIs are still evolving. Prefer the architecture that serves
  the long-term engine direction, even when it requires a broad rewrite.

## Verification

For build verification, use:

```sh
cmake --build build
```

If changing CMake or adding files, configure first:

```sh
cmake -S . -B build
cmake --build build
```

For shader changes, run:

```sh
engine/shaders/compile_shaders.sh
```

Example/application shaders are compiled by their CMake runtime-asset target;
build `leisure_example_assets` (or the owning executable) instead of checking
example SPIR-V into `engine/shaders`.

For packaging changes, run and inspect:

```sh
cmake --build build --target package
unzip -l build/leisure_engine-*.zip
```

Verify that the package omits `slangc`, launch at least one packaged rendering
example in an environment without `VULKAN_SDK`, and confirm dynamic shader
fallback remains in the application process.

For rendering changes, run the relevant executable from `build/bin` when local graphics support is available. If execution is not possible in the current environment, report that clearly.

Useful rendering regressions:

```sh
./build/bin/directional_shadow
./build/bin/gltf_demo
./build/bin/animation_demo
./build/bin/physics_falling
./build/bin/physics_character
./build/bin/instancing
./build/bin/render_texture
./build/bin/post_processing
./build/bin/runtime_overlay
```

`directional_shadow` exercises compute dispatch, `ToolUI`, depth-only rendering, texture arrays, and CSM. `gltf_demo` exercises glTF/PBR, IBL baking, and skybox rendering. `animation_demo` exercises property animation, glTF skeletal evaluation, GPU skinning, and `ToolUI`.

`physics_falling` and `physics_character` exercise Jolt integration, procedural collision visuals, PBR/IBL, CSM, and the shared performance overlay. `instancing` verifies that triangle statistics include instance counts.

`render_texture` exercises offscreen color/depth attachments and unified
texture consumption. `post_processing` exercises the HDR graph, built-in and
custom effects, final tone mapping, and UI overlay composition.
`runtime_overlay` exercises runtime HUD panels, labels, progress bars, lines,
and world-space labels.

## Agent Working Rules

- Read nearby code before editing.
- Protect user work: do not revert unrelated changes.
- Keep public API backend-agnostic.
- Prefer `rg` for code search.
- Use `apply_patch` for manual edits.
- State which build or run verification was performed.
- When fixing rendering behavior, inspect both C++ binding code and matching Slang shader layouts.
- Do not preserve compatibility for existing public APIs, private APIs, serialized
  development data, or examples unless a task explicitly requires it. Remove or
  redesign obsolete APIs instead of adding transitional compatibility layers.
- Base refactoring, implementation strategy, and design decisions on the intended
  long-term architecture. Do not introduce temporary designs merely to reduce the
  size of a change.
- For every refactor or API change, audit all examples and update applicable
  examples to exercise the new API. Examples should demonstrate the preferred
  engine workflow rather than legacy usage.
- Add API documentation comments to every newly introduced public API, including
  public types, methods, functions, fields, and enum values where their meaning is
  not already self-evident from a documented enclosing contract.
