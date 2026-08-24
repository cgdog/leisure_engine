# ADR 0008: World Simulation Boundary

Status: Accepted
Date: 2026-08-24

## Context

`Engine` previously owned `Scene`, `PhysicsWorld`, physics pause/manual-step and
fixed-step accumulator state, elapsed world time, and reusable
`RenderFrameData` storage alongside window, RHI, swapchain, renderer, UI, and
process resource services. `FrameScheduler` named the simulation phases but
their state and implementation remained embedded in the process-level facade.

That ownership shape prevents a headless simulation container and makes future
preview/play world isolation require another Engine, window, and graphics
stack. Renaming `Scene` would not solve the problem because Scene is the
hierarchy/component facade, not the owner of all simulation lifetimes.

## Decision

- The public runtime simulation container is named `World`.
- `World` owns exactly one `Scene`, an optional `PhysicsWorld`, its world clock,
  physics pause/manual-step/fixed-step state, and reusable `RenderFrameData`.
- `World::AdvancePhysics` owns fixed-step planning.
  `World::UpdateAndExtract` updates Scene state and produces the immutable
  renderer snapshot.
- `World` does not own a window, input device, audio device/mixer, renderer,
  RHI device, swapchain, RenderGraph, or process resource cache.
- Engine owns one active World in Phase 1. `Engine::GetWorld` exposes it;
  existing `GetScene`, physics getter, pause, and single-step APIs forward to
  that World for source compatibility.
- Renderer continues to consume only `RenderFrameData` and cannot query World
  or Scene.
- ECS and a world manager/create-activate-destroy API are outside this change.

## Consequences

- Engine no longer directly stores Scene, PhysicsWorld, physics accumulator,
  or render snapshot state.
- A World can be initialized and updated without window or graphics services.
- Multiple standalone World instances already isolate Scene, time, and snapshot
  storage, but Engine still schedules only its single active World.
- Cascaded-shadow extraction augmentation remains Engine/renderer orchestration
  because World must not own renderer resources.
- Before extraction becomes concurrent or snapshots outlive one synchronous
  Tick, World storage must expand to immutable per-frame-slot snapshots.

## Validation

- `leisure_world_tests` covers lifecycle, reusable snapshot ownership, safe
  physics-disabled controls, and two-world Scene/time/snapshot isolation.
- `leisure_frame_scheduler_tests` preserves lifecycle rollback and phase order.
- Full engine/editor/example builds validate the compatibility forwards.
- Leisure Aquarium remains the external D3D12 build and runtime smoke gate.
