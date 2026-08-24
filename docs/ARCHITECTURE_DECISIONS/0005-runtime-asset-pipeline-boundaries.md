# ADR 0005: Runtime Asset Pipeline Boundaries

Status: Accepted
Date: 2026-07-03

## Context

`ResourceManager` currently combines path resolution, cache keys, file parsing,
CPU resource data, GPU texture creation, environment IBL bake, and loader
diagnostics. The editor now has asset manifest, import settings, material asset
authoring, dependency/reference diagnostics, preview cache, and dirty guards.

Runtime and editor asset semantics need to converge without making renderer hot
paths depend on strings or editor-only data.

## Decision

Split the runtime asset pipeline into explicit boundaries over time:

- `RuntimePaths`: operating-system executable discovery, packaged resource
  roots, and per-application writable roots.
- `ResourceLocator`: unique named mounts, logical resource identifiers,
  mount-boundary checks, and structured diagnostics.
- CPU loaders: texture, glTF, audio, environment, material, and procedural mesh
  loaders that return CPU-side data without creating GPU resources.
- Runtime asset identity: an `AssetId`/GUID bridge that can understand editor
  manifest data while keeping hot render paths handle-based.
- `GPUUploadQueue`: staging, mipmap generation, format fallback, readback, and
  fence-deferred release.
- `RenderAssetManager`: renderer handle cache, placeholders, fallback textures,
  and eventual async request integration.
- Environment bake service: runtime fallback plus future offline/cacheable IBL
  bake artifacts.

## Consequences

- `ResourceManager` can shrink from a monolithic synchronous loader into a
  facade over loaders, path policy, cache policy, and upload services.
- Editor and runtime diagnostics can share path and asset identity rules.
- Async loading can be introduced without changing material and scene APIs all
  at once.

## Implementation Notes

The runtime path-policy slice is implemented:

- `RuntimePaths` is the only executable-discovery implementation and never
  falls back to `argv[0]` or the working directory.
- `ResourceLocator` requires `scheme://path`, rejects absolute/bare paths,
  rejects duplicate mounts, and detects lexical and symlink escapes.
- Standard mounts are `engine://`, `game://`, `user://`, and `cache://`.
- `Engine` owns the paths and locator and injects the locator into Renderer and
  ResourceManager.
- ResourceManager and all shader-loading APIs consume logical identifiers.
- Model loading has a two-phase slice: `PrepareModel` parses model, image,
  material, mesh, skin, animation, and complete RGBA8 mip data in an isolated
  CPU-only staging manager; `CommitPreparedModelStep` starts a bounded number
  of new texture uploads, polls existing tickets, and publishes the ordinary
  ResourceManager handles on the destination manager's owning thread.
  `BeginRHITextureUpload`
  copies source bytes into backend-owned staging and returns a backend-neutral
  pollable ticket. Vulkan submits the copy with a fence and never waits queue
  idle from `Poll`; D3D12 and Metal currently return immediate-completion
  tickets. A texture enters the ResourceManager cache only after its ticket
  completes. The synchronous `LoadModel` and `CommitPreparedModel` paths remain
  available.
- Editor project changes replace the `game://` mount and call
  `RenderAssetManager::ClearCaches` to release cached renderer assets and the
  paired CPU resource cache as one operation.
- Asset Browser, SceneRuntimeBridge, and runtime loader diagnostics share
  `ResourceLocation` details.
- Build-tree, install, and package layouts use `resources/engine` and
  `resources/game`.
- The former search-path resolver and working-directory fallback were deleted.

## Validation

- `leisure_runtime_paths_tests`, `leisure_resource_locator_tests`, and
  `leisure_resource_manager_tests` cover discovery, mounts, missing resources,
  invalid identifiers, cache identity, boundary escapes, isolated model
  preparation, missing-path diagnostics, incremental commit, and texture-handle
  remapping.
- `leisure_editor_scene_runtime_bridge_tests` covers missing glTF diagnostics
  that include logical identifier, scheme, mount root, physical candidate, and
  existence details.
- `leisure_editor_asset_reference_tests` covers resolver-backed scene
  reference diagnostics for mount hits, missing files, invalid absolute
  references, and `..` paths that escape the game mount.
- `leisure_editor_asset_preview_tests` covers the shared preview/validation
  path resolution detail formatter used by Asset Browser loader failures.
- Existing editor serialization diagnostics tests cover the local file
  operation detail reused by Material, Scene, and Shader asset failures.
- `leisure_editor_asset_diagnostics_tests` covers logical-location and
  shader-reflection diagnostic helpers.
- `leisure_editor_scene_runtime_bridge_tests` links the shared diagnostics
  helper and keeps covering bridge-side missing glTF path details.
- Add broader loader tests that do not require GPU devices while extracting
  the remaining texture/environment/audio CPU loaders.
- Extend the ticket slice into a shared upload queue with cancellation,
  byte/time budgets, priorities, multiple in-flight uploads, and deferred
  destruction. Current RHI conformance covers staging ownership, completion,
  texture extraction, and readback on compiled backends.
- Verify editor asset references and runtime ResourceManager diagnostics report
  consistent path and asset-root information.
