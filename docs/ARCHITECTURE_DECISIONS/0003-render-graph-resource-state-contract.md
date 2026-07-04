# ADR 0003: RenderGraph Resource State Contract

Status: Proposed
Date: 2026-07-03

## Context

The current `RenderGraph` records pass resource reads and writes, performs a
stable dependency sort, and executes callbacks. It does not yet own transient
resources, explicit resource states, barrier planning, load/store operations,
queue ownership, pass culling, or compiled graph diagnostics.

The renderer already relies on this graph for main scene, deferred,
post-processing, shadow, overlay, and ToolUI pass ordering. Any upgrade must
preserve the current stable hazard-ordering behavior.

## Decision

Evolve `RenderGraph` from a pass sorter into a resource state compiler in
small slices.

The next graph contract should introduce:

- Imported resources for renderer-owned textures and backbuffer.
- Transient texture descriptors for graph-created temporary render targets.
- Access declarations that distinguish sampled read, color write, depth write,
  storage read/write, transfer, and present.
- A `CompiledRenderGraph` containing pass order, resource lifetime, barriers,
  and debug labels.
- A dump/debug path for pass order and resource transitions.

The existing stable dependency-sort semantics remain the compatibility floor.

## Consequences

- RHI backends can receive explicit state transitions instead of relying on
  hidden begin/end rendering behavior.
- Post-processing and deferred passes can eventually use transient allocation
  and aliasing.
- The public callback style can remain while the internal graph compiler grows.

## Validation

- Existing `leisure_render_graph_tests` must continue to pass.
- Add tests for compiled pass order, imported/transient resource lifetime, and
  barrier generation before moving barriers out of backend helpers.
- Keep forward, deferred, post-processing, shadow, overlay, and ToolUI examples
  visually equivalent across the migration.
