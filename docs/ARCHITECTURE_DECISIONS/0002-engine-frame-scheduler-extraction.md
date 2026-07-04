# ADR 0002: Engine Frame Scheduler Extraction

Status: Accepted
Date: 2026-07-03

## Context

`Engine` currently owns the main loop and directly sequences platform events,
ToolUI, application callbacks, physics, scene update, overlay build,
RenderGraph construction, renderer execution, late UI passes, present, and
performance stats. This is easy to use, but it makes play mode, fixed update,
headless tests, multi-world previews, and subsystem scheduling harder to evolve.

The current callback order is also a public compatibility contract for examples
and editor workflows, so extracting scheduling must be incremental.

## Decision

Keep `leisure::Engine` as the public facade, but extract the frame phase
sequence into an internal `FrameScheduler`.

The first scheduler slice should:

- Preserve the current `Engine::Run` callback order.
- Represent each phase with an explicit method or small command object.
- Accept an `EngineContext`-like struct with references to window, input,
  scene, renderer, resources, physics, audio, UI, and stats.
- Keep ownership in `Engine` during the first slice.
- Make fixed update, render extraction, UI build, RenderGraph compile/execute,
  and present visible as separate phases.

## Consequences

- `Engine::Run` can become thinner without forcing public API changes.
- Tests can target phase ordering and callback behavior before deeper runtime
  world or play-mode changes.
- More code will initially exist in both `Engine` and scheduler helpers until
  ownership boundaries are fully clarified.

## Implementation Notes

The first slice is implemented as an internal `FrameScheduler` under
`engine/src/core/`. `Engine::Run` routes ToolUI, application update, user
update, physics, scene extraction, overlay build, and RenderGraph setup stages
through explicit phase steps.

The second slice also routes frame-slot wait, swapchain acquire, command
recording begin/end, renderer execution, command submission, screenshot
capture, present, performance stats end, and frame-index advance through named
phases. Ownership remains in `Engine`, and public API is unchanged.

The third slice routes input begin/update, platform/window update, frame timing,
performance stats begin, and audio update through named phases. Platform close
uses a non-error phase stop so normal window shutdown does not produce a frame
failure log.

The scheduler uses function pointers plus a caller-owned context pointer to
avoid per-frame `std::function` allocation in the main loop.

## Validation

- `leisure_frame_scheduler_tests` covers phase ordering, failure short-circuit,
  empty callbacks, and stable phase labels, including the input/platform/timing
  phases.
- Keep existing examples working without application-level migration.
- Use fixed-frame example smoke tests before changing callback order.
