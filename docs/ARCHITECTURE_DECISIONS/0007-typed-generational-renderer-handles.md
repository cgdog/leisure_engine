# ADR 0007: Typed Generational Renderer Handles

Status: Accepted
Date: 2026-08-24

## Context

Renderer resources previously used aliases of `uint32_t`. A mesh handle could
therefore be passed where a texture or material handle was expected, and a
destroyed numeric value could silently resolve to a later resource if the
identifier space was ever reused. Monotonic counters avoided reuse only until
overflow and made long-running cache churn consume an unbounded identifier
space.

RenderGraph-local handles are a different identity domain. They identify an
SSA declaration within one graph compile and must not share invalid sentinels
or representation with persistent renderer resources.

## Decision

- Every persistent renderer resource family uses
  `RendererHandle<ResourceTag>`, containing a 32-bit slot index and a 32-bit
  generation.
- Resource tags make mesh, texture, material, pipeline, shader-module, shader,
  and buffer handles incompatible at compile time. Instance buffers remain an
  alias of `BufferHandle` because both use the same registry.
- Each renderer registry owns a generational allocator. Destroying a live
  resource increments its slot generation before reuse; lookup and destruction
  use the complete handle, so a stale generation cannot affect the replacement.
- Slot zero is reserved. `BACKBUFFER_TEXTURE` remains a typed special token and
  is never issued by the texture allocator.
- Packed 64-bit conversion is explicit and is limited to diagnostics or
  serialization boundaries. Ordinary APIs do not accept or return integral
  renderer handles.
- RenderGraph texture and buffer handles retain graph-local `uint32_t` IDs with
  their own max-value invalid sentinel.

## Consequences

- Cross-resource-family mistakes fail at compile time.
- Cache eviction and project switching may reuse slots without making stale
  handles resolve to new GPU resources.
- Renderer cleanup invalidates all live generations before a renderer instance
  can initialize again.
- Serialized or UI-bound renderer identities must use `ToPacked` and
  `FromPacked`; the packed value is an opaque identity, not an arithmetic ID.
- The handle representation is public but allocator ownership remains private;
  callers may inspect index/generation for diagnostics but must not manufacture
  live handles.

## Validation

- Compile-time assertions prove texture and mesh handles are distinct and not
  implicitly convertible.
- `RendererHandleTest.ReusedTextureSlotRejectsStaleGeneration` proves a reused
  texture slot receives a new generation and that the stale handle cannot
  resolve or destroy the replacement.
- RenderGraph tests use explicit test handles and continue to validate the
  separate graph-local identity domain.
