# ADR 0010: Single Application Lifecycle

Status: Accepted

Date: 2026-08-24

## Context

Engine exposed an `Application` receiver and a collection of independent
single-slot callbacks for update, Tool UI, runtime overlay, RenderGraph, close
requests, suspended ticks, and legacy raw-command-buffer rendering. A product
could therefore have two adjacent update phases, silently replace a callback,
or retain captures whose lifetime was unrelated to the running application.
`SetApplication(Application*)` also allowed the lifecycle receiver to change
while the engine was active.

## Decision

`Application` is the only product-wide lifecycle receiver. Engine accepts it
explicitly through `Run(Application&)` or `Tick(Application&)`. Small programs
construct one `ApplicationCallbacks` value and pass that complete bundle to
`Run`; Engine adapts it to the same lifecycle contract for that synchronous run.

The lifecycle contains start, update, Tool UI, runtime overlay, RenderGraph,
close-request, suspended-tick, and shutdown hooks. There is one application
update phase. Application rendering extensions declare RenderGraph passes;
there is no raw pre-render command-buffer callback. The external first-present
cover handoff remains separate because it is a one-shot host/presentation
transaction rather than application frame logic.

Engine rejects attempts to change the receiver while running. It waits for
submitted GPU work before `OnShutdown`, invokes shutdown at most once for a
started receiver, and clears the borrowed pointer before returning from a
stopped run.

`Engine::Initialize` returns its request-local `EngineInitializationResult`
directly. Initialization diagnostics are no longer read from mutable
"last result" state.

## Consequences

- Application phase ordering and callback lifetime have one owner.
- Examples use a compact callback bundle; Editor and Aquarium use overrides.
- Replacing or composing behavior is explicit in application code rather than
  hidden in Engine setters.
- The change is source-breaking by design; no deprecated callback layer is
  retained.
- Service nullability, grouped configuration, asset results, and narrower
  renderer/UI contracts remain separate follow-up decisions.

## Validation

- Frame scheduler tests cover the single application update phase and callback
  adapter dispatch.
- The architecture check rejects reintroduction of removed Engine lifecycle
  setters and `UserUpdate`.
- All examples, Editor, and Leisure Aquarium compile against the same API.
