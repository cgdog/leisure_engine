# ADR 0006: Renderer GPU Resource Ownership

Status: Accepted
Date: 2026-08-24

## Context

`ResourceManager::Texture` previously owned `IRHITexture` and `IRHISampler`
objects while `Renderer` stored borrowed raw pointers behind a `TextureHandle`.
Clearing the CPU resource cache could therefore destroy objects that a live
renderer handle still resolved successfully. The same implicit registration API
was also used by renderer helpers whose surrounding objects intentionally own
their RHI textures.

This split ownership cannot safely support cache eviction, project switching,
asynchronous uploads, or future generational renderer handles.

## Decision

- `Renderer` is the exclusive owner of GPU objects used by ordinary loaded
  texture assets.
- `IRenderer::AdoptTexture` accepts `unique_ptr<IRHITexture>` and
  `unique_ptr<IRHISampler>` and keeps both alive until `DestroyTexture` or
  renderer shutdown.
- `ResourceManager::Texture` may temporarily own upload output, but
  `RenderAssetManager::RegisterTexture` transfers that ownership exactly once.
  The CPU resource no longer exposes borrowed RHI getters.
- External renderer helpers use the explicitly named
  `IRenderer::RegisterBorrowedTexture`. Their enclosing owner must outlive the
  renderer handle and destroy that handle before releasing the native objects.
- `RenderAssetManager::ClearCaches` waits for renderer work, destroys its
  cached renderer handles without duplicate destruction, then clears the paired
  `ResourceManager` cache. Business code no longer coordinates the two cache
  owners manually.

## Consequences

- Clearing `ResourceManager` alone cannot invalidate an adopted texture.
- Cache reset can make old renderer handles deterministically invalid instead
  of leaving a successful lookup backed by freed memory.
- Multiple aliases for the same staged `Texture` resolve to one adopted
  renderer handle.
- Borrowed registration remains available for shadow maps and UI upload
  resources, but the lifetime exception is visible at every call site.
- `ResourceManager` still performs texture upload today. Moving upload staging
  into a dedicated queue/registry remains a later asset-pipeline step.
- Renderer resource lifetime identity is now protected by the typed
  generational contract in ADR 0007.

## Validation

- `leisure_renderer_transient_pool_tests` proves adopted resources are released
  with their handle and borrowed resources remain externally owned.
- `leisure_resource_manager_tests` preserves CPU texture import/cache behavior.
- Editor and external-game builds cover the renamed API and the consolidated
  cache reset path.
- Ownership changes run `tools/check_shared_ptr_allowlist.py`; this decision
  introduces no shared ownership.
