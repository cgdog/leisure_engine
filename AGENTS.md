# AGENTS.md

This file gives AI agents the project context needed to work on `leisure_engine`.

## Project Overview

`leisure_engine` is an in-development C++ game engine. The current focus is rendering, physics, input/events, animation, terrain, audio, serialization, a small scene layer, resource loading, engine-integrated tooling, runtime HUD rendering, and example programs used to validate engine features.

- Language: C++20.
- Build system: CMake.
- IDE: VS Code.
- Shader language: Slang (`.slang`), currently compiled to SPIR-V for Vulkan.
- Current graphics backend: Vulkan only.
- Current physics backend: Jolt Physics 5.5.0.
- Planned graphics backends: Metal, D3D12, and potentially others.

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
- `engine/src/rhi/backend/vulkan/`: Vulkan RHI implementation details.
- `engine/src/ui/`: internal `ToolUI` backend, currently Dear ImGui with
  GLFW and Vulkan, plus the lightweight runtime overlay renderer.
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
- `engine/shaders/`: Slang shader sources and generated `.spv` files.
- `engine/shaders/post_processing/`: shared fullscreen, bloom, vignette,
  tone-mapping, and post-process example shaders.
- `third_party/`: vendored dependencies.
- `editor/`: standalone editor application, built only when
  `LEISURE_BUILD_EDITOR=ON`.
- `editor/docs/`: editor architecture and implementation planning documents.

## Build And Run

Typical build:

```sh
cmake -S . -B build
cmake --build build
```

The root `CMakeLists.txt` sets C++20, builds `engine`, `examples`, and `third_party`, and writes runtime binaries to `build/bin`.

Third-party dependencies used by the normal build must be vendored as source
under `third_party/` and built from local files. Do not use `FetchContent`,
`ExternalProject`, configure-time downloads, or package-manager bootstrap steps
for required dependencies. A developer must be able to delete `build/`, work
offline, run `cmake -S . -B build`, and configure successfully without network
access. When adding or updating a dependency, place the needed source and
license files under `third_party/` and wire it into CMake from that local path.

The RHI backend is selected with the `LEISURE_RHI_BACKEND` CMake cache variable:

```sh
cmake -S . -B build -DLEISURE_RHI_BACKEND=VULKAN
```

`VULKAN` is the only implemented backend today. `METAL` and `D3D12` are placeholders in the factory layer.

Compile shaders with:

```sh
engine/shaders/compile_shaders.sh
```

This script expects `slangc` either on `PATH` or under `$VULKAN_SDK/bin/slangc`.

CMake itself discovers Slang through `slangConfig.cmake`. It searches
`LEISURE_SLANG_ROOT`, `SLANG_ROOT`, `VULKAN_SDK`, repository-local Slang
installations, and normal CMake package paths. Configuration must fail if the
Slang package, runtime, compiler, or required compiler plugins are missing.
Runtime C++ code must not reconstruct the SDK path from environment variables.

Create the distributable ZIP with:

```sh
cmake --build build --target package
```

The package keeps executables, `slangc`, dynamically loaded Slang plugins, and
runtime libraries together at its top level. Keep shaders and assets in their
existing subdirectories.

External game targets can include `cmake/LeisureRuntimeAssets.cmake` and call
`leisure_copy_runtime_assets(target ASSET_ROOT /path/to/assets)` to copy engine
shaders and the game's runtime asset root beside the executable.

## Architecture Notes

The engine builds a static library target named `leisure_engine`.

Main public layers:

- `leisure::Engine`: owns the application lifecycle, window, RHI device, swapchain, renderer, scene, command buffers, and frame sync objects.
- `EngineConfig::application_name` names the application for backend tools,
  and `Engine::RequestShutdown` is the preferred game-level way to exit the
  main loop.
- `leisure::PerformanceStats`: records FPS, frame/CPU time, executed draw calls, and triangle counts.
- `leisure::Scene` / `leisure::SceneNode`: simple scene hierarchy and draw-call submission layer.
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

Current implementation flow:

1. `Engine::Initialize` creates enabled subsystems, the platform window, RHI device, swapchain, renderer, scene, and sync resources.
2. Examples create resources through `ResourceManager` and `IRenderer`.
3. Scene nodes store mesh/pipeline/texture/material handles and produce `DrawCall` data.
4. `Engine` creates a `RenderGraph`, applications add optional passes through
   `SetRenderGraphCallback`, and the renderer appends the main scene or
   post-processing passes.
5. Backend-specific objects are created through factory functions in `engine/src/rhi/rhi_factory.cpp`.
6. HDR environment maps are uploaded by `ResourceManager` and baked by the Vulkan backend into irradiance, prefiltered specular, and BRDF LUT textures for PBR IBL.
7. Optional `ToolUI` rendering is owned by `Engine`; examples enable it through `EngineConfig::enable_tool_ui` and register `Engine::SetToolUICallback`.
8. Optional runtime overlay rendering is owned by `Engine`; applications enable it through `EngineConfig::enable_overlay_ui` and register `Engine::SetOverlayUICallback`.
9. Directional-shadow and physics examples add CSM depth passes through
   `CascadedShadowMap::AddRenderGraphPasses`. `SetPreRenderCallback` remains a
   legacy compatibility hook wrapped as an early graph pass.
10. Instanced draws bind `InstanceData` through the reflected `gInstanceData` storage buffer and use the RHI draw instance count.

Frame callback order is:

1. Begin the performance sample, start the active `ToolUI` backend frame, render the optional performance overlay, invoke `Engine::SetToolUICallback(ToolUI&)`, and finalize Tool UI draw data.
2. Invoke `Engine::SetRenderCallback` to update frame state and submit scene draws.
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

Planned editor direction:

- Build and iterate on the standalone `leisure_editor` executable under
  `editor/`, gated by `LEISURE_BUILD_EDITOR`.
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
- The first M3 asset slice is implemented: `AssetDatabase` scans the editor
  `assets/` root, Asset Browser can refresh/search/select assets, and glTF/glb
  assets can create document entities saved by relative path and previewed
  through `SceneRuntimeBridge`. `leisure_editor_asset_database_tests` covers
  extension classification, scan results, directory parent recording,
  search/type/directory filtering, missing-root empty scans, and non-directory
  root errors.
- The second M3 render-component slice is implemented: the Create menu can add
  procedural Cube, Sphere, and Plane entities, and the MeshRenderer inspector
  edits procedural base color, roughness, and metallic values saved in
  `.lescene` and reflected into the runtime simple-color material preview.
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
  for that override.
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
  references, shows missing-reference counts, and displays reference source,
  usage, status, and resolved path details.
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
- The seventh M5 light-visualization slice is implemented: the editor Viewport
  overlays editor-only light origin markers plus directional/range hints for
  visible LightComponent entities, supports hover and click selection for those
  overlays, and tests camera overlays before light overlays before mesh picking.
- The eighth M5 light-transform slice is implemented: point, spot, and area
  light positions are derived from the entity world Transform; Light Position
  Inspector edits write back to Transform, translate gizmo/reparent operations
  refresh serialized `light.position`, and runtime light submission uses the
  node world position.
- The ninth M5 preview-stats slice is implemented: the Performance panel shows
  editor entity/component counts, runtime bridge node count, and physics body
  count in addition to RHI/FPS/frame/draw/triangle/UI stats.
- The first M6 project-workflow slice is implemented: the Project panel edits
  project root and scene path, supports New/Open Project, Save Scene As, Load
  Scene Path, and a persistent recent projects list stored in the user config
  `editor_settings.json`. `.leisureproject` files are implemented via
  `SaveSystem`; New Project writes one, and Open Project accepts either a
  project root or the `.leisureproject` file path. Project root plus
  `.leisureproject` `asset_root`, `startup_scene`, and `editor.last_open_scene`
  update the editor asset root, ResourceManager search paths,
  RenderAssetManager cache, asset scan, and current scene path. New Scene, Load
  Scene, New/Open Project, menu Exit, and OS window close now run through a dirty-scene
  Save First/Discard/Cancel flow backed by `ProjectActionGuard`. OS close uses
  `Engine::SetCloseRequestCallback` so the editor can cancel the close request.
  `LEISURE_BUILD_TESTS` adds `leisure_editor_serialization_tests` for
  `.leisureproject` and `.lescene` roundtrips plus project path utility
  coverage, and `leisure_editor_project_action_tests` for dirty action
  deferral, cancel, and save-failure restoration. `leisure_editor_document_tests`
  covers default document entities, parent validation, reparent cycle
  prevention, subtree deletion, duplicate subtree ID/parent remapping, and
  command-stack undo/redo snapshot restoration. `leisure_editor_asset_database_tests`
  covers Asset Browser scan and filter behavior. The Project panel shows the
  latest project/scene file operation status, including save/load errors and
  backup recovery. First-pass resource path diagnostics are implemented; finer
  loader warn/error surfacing and broader non-rendering editor tests are still
  pending.
- Use an editor-owned `EditorDocument` with stable entity IDs as the source of
  saved scene data. Do not serialize runtime `SceneNode*`, renderer handles, RHI
  objects, or backend-native handles.
- Synchronize editor documents into the runtime `Scene` through an explicit
  bridge layer. Runtime `Scene` remains the preview/execution representation,
  not the authoritative on-disk document.
- Store project and scene asset references as normalized paths relative to the
  editor project root until an asset GUID manifest exists.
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
- Prefer RAII ownership with `std::unique_ptr` and shared resources with `std::shared_ptr`, matching existing code.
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

- Author shaders in Slang (`.slang`) under `engine/shaders/`.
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
- `ShaderCompiler` is an internal renderer helper. Its configured development
  compiler path comes from CMake; packaged builds resolve `slangc` beside the
  executable before using that development path.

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

- Vulkan is the only working RHI backend.
- Metal and D3D12 are future targets, so design new rendering APIs around abstract RHI concepts.
- Primitive rendering is implemented for quad, sphere, capsule, cylinder, cube, icosphere, cone, and related meshes.
- Jolt rigid bodies and `CharacterVirtual`-based capsule character control are integrated behind the public physics wrapper.
- Instanced rendering supports per-instance transforms/colors through backend-independent renderer and scene APIs.
- Performance statistics can be enabled through `EngineConfig::enable_performance_stats`; the shared overlay automatically enables `ToolUI`.
- glTF loading and PBR material rendering exist, including GPU-baked diffuse irradiance and specular IBL in the Vulkan backend.
- Compute pipelines, reflected storage-buffer binding, dispatch, and compute memory barriers are implemented by the renderer and Vulkan RHI.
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
- Renderer/resource APIs are still evolving; prefer small, testable improvements over large rewrites.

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

For packaging changes, run and inspect:

```sh
cmake --build build --target package
unzip -l build/leisure_engine-*.zip
```

Verify packaged `slangc` in an environment without `VULKAN_SDK`, and launch at
least one packaged rendering example from the extracted directory.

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
