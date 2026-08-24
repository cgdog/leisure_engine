# ADR 0009: Enforceable Module Boundaries

Status: Accepted
Date: 2026-08-24

## Context

Leisure Engine is still aggregated into one static library, and its public
headers contain reviewed bidirectional top-level dependencies. Documentation
alone cannot prevent a new include edge, an RHI backend dependency on concrete
Renderer state, or implementation-only types leaking into the public SDK.

The immediate migration must remain source-compatible for Aquarium and the
examples while making future boundary cleanup monotonic.

## Decision

- The concrete `Renderer` header lives at private
  `engine/src/render/renderer_impl.h`. Public consumers use `IRenderer` and
  render contracts; focused implementation tests receive an explicit private
  include path.
- RHI backend sources must not include `renderer_impl.h`.
- Renderer implementation sources must not query `World` or mutable Scene
  state. They consume `RenderFrameData`.
- World may use the immutable frame-data contract but must not own or include
  Renderer implementation, RenderGraph, RHI, swapchain, or window details.
- `tools/check_architecture_boundaries.py` records the reviewed top-level
  public include-edge baseline. Removing an edge is allowed; adding an edge
  fails until an architecture review deliberately updates the baseline.
- The same check protects private-header placement and typed generational
  renderer handle aliases.
- The check runs in CTest, the tracked Windows development/test presets, and a
  lightweight pull-request workflow. Display-dependent conformance remains a
  separate opt-in lane.

## Consequences

- Existing public include cycles are not declared acceptable forever, but they
  cannot grow silently while internal targets are introduced incrementally.
- Moving `renderer_impl.h` is source-breaking only for clients that depended on
  a concrete implementation type that was never intended as the renderer
  contract.
- The baseline is a review mechanism, not a desired DAG. Milestone 1 should
  remove entries as foundation, render-contract, RHI, Scene, runtime, and
  facade targets become executable build boundaries.
- Tests of private implementation behavior are explicit about that privilege.

## Validation

- `python tools/check_architecture_boundaries.py`
- `ctest --test-dir <build> -R leisure_architecture_boundary_check`
- `cmake --list-presets`
- Full Windows engine build and Leisure Aquarium D3D12 runtime smoke test.
