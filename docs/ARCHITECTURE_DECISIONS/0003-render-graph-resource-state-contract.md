# ADR 0003: RenderGraph Resource State Contract

Status: Accepted
Date: 2026-07-03
Updated: 2026-08-24

## Context

`RenderGraph` began as a stable dependency sorter with pass callbacks. It now
compiles versioned texture and buffer reads/writes, imported and transient
resources, explicit states and subresources, attachment load/store operations,
barrier batches, lifetime/aliasing plans, pass culling, exports/presentation,
diagnostics, profiling, and execution-time resource resolution.

The renderer already relies on this graph for main scene, deferred,
post-processing, shadow, overlay, and ToolUI pass ordering. Any upgrade must
preserve the current stable hazard-ordering behavior.

## Decision

Keep `RenderGraph` as the backend-neutral resource state compiler between
renderer pass construction and RHI command recording. Its contract includes:

- Imported resources for renderer-owned textures and backbuffer.
- Transient texture descriptors for graph-created temporary render targets.
- Access declarations that distinguish sampled read, color write, depth write,
  storage read/write, transfer, and present.
- A compiled plan containing pass order, resource lifetime, aliasing, barriers,
  and debug/profiling labels.
- A dump/debug path for pass order and resource transitions.

The existing stable dependency-sort semantics remain the compatibility floor.

## Consequences

- RHI backends receive explicit state transitions instead of inferring graph
  hazards from hidden begin/end rendering behavior.
- Post-processing, deferred, shadow, and scene passes share transient allocation
  and aliasing rules.
- The public callback style can remain while the internal graph compiler grows.
- RenderGraph-local handles remain a separate, versioned SSA identity domain;
  they are not renderer persistent resource handles.

## Validation

- Existing `leisure_render_graph_tests` must continue to pass.
- Keep tests for compiled pass order, versioning, imported/transient lifetime,
  culling, barriers, aliasing, attachments, exports, and invalid graph shapes.
- Keep forward, deferred, post-processing, shadow, overlay, and ToolUI examples
  visually equivalent across the migration.
