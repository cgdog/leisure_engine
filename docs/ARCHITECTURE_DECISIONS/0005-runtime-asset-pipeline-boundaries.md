# ADR 0005: Runtime Asset Pipeline Boundaries

Status: Proposed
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

- `ResourcePathResolver`: search paths, normalized paths, asset-root boundary
  checks, and path diagnostics.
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

The first path-policy slice is implemented:

- `ResourcePathResolver` owns search path normalization and the legacy
  `ResolvePath` string-returning behavior.
- `ResolvePathWithDiagnostics` exposes structured fields for source,
  existence, matched search path, inside-root status, and escaped-root status.
- `IsPathInsideRoot` and `IsPathInsideSearchPaths` provide reusable
  asset-root boundary checks without pulling in `ResourceManager`.
- `ResourceManager` delegates search path behavior to `ResourcePathResolver`.
- `ResourceManager::ResolvePathWithDiagnostics` forwards the structured result
  for runtime/editor callers.
- `SceneRuntimeBridge` asset diagnostics and editor environment map diagnostics
  have started consuming structured resolution details instead of only
  formatting the raw resolved path.
- Asset Browser scene references and material dependency references now reuse
  `ResourcePathResolver` for source, matched root, absolute-reference, and
  escaped-root diagnostics while preserving existing reference status filters.
- Asset Browser ResourceManager-backed preview and validation failures now
  append shared resolver details for Texture, glTF, Environment, and Material
  albedo texture paths instead of relying only on loader-specific text.
- Asset Browser shader preview and validation reflection failures now append
  local file-operation diagnostics, matching the Material and Scene serializers'
  existing file-context behavior.
- `asset_diagnostics` centralizes the first reusable editor-side formatting
  helpers for search paths, resolver details, loader failures, shader
  reflection failures, and environment asset diagnostics. `SceneRuntimeBridge`
  now reuses the same resolver-detail formatting as Asset Browser diagnostics.

## Validation

- Existing `leisure_resource_path_resolver_tests` and
  `leisure_resource_manager_tests` must keep passing.
- `leisure_resource_path_resolver_tests` covers search-root hits, missing
  fallback, absolute paths, root-boundary checks, and `..` paths that escape a
  configured asset root.
- `leisure_editor_scene_runtime_bridge_tests` covers missing glTF diagnostics
  that include requested path, resolution source, existence, inside-root, and
  matched search path details.
- `leisure_editor_asset_reference_tests` covers resolver-backed scene
  reference diagnostics for search-root hits, missing files, absolute
  references, and `..` paths that escape the asset root.
- `leisure_editor_asset_preview_tests` covers the shared preview/validation
  path resolution detail formatter used by Asset Browser loader failures.
- Existing editor serialization diagnostics tests cover the local file
  operation detail reused by Material, Scene, and Shader asset failures.
- `leisure_editor_asset_diagnostics_tests` covers the extracted search-path,
  resolver-detail, and shader-reflection diagnostic helpers.
- `leisure_editor_scene_runtime_bridge_tests` links the shared diagnostics
  helper and keeps covering bridge-side missing glTF path details.
- Add loader tests that do not require GPU devices before extracting CPU
  loaders.
- Add upload queue tests with fake or offscreen RHI once RHI conformance exists.
- Verify editor asset references and runtime ResourceManager diagnostics report
  consistent path and asset-root information.
