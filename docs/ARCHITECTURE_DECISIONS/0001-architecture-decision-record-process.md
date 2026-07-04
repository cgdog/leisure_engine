# ADR 0001: Architecture Decision Record Process

Status: Accepted
Date: 2026-07-03

## Context

`leisure_engine` is growing across renderer, RHI, scene, editor, assets,
physics, audio, UI, serialization, and examples. Several upcoming changes are
architectural rather than local implementation details. Without a small written
decision trail, future refactors can accidentally re-open settled tradeoffs or
break implicit contracts.

## Decision

Use lightweight Architecture Decision Records under
`docs/ARCHITECTURE_DECISIONS/` for long-lived engine decisions.

Each ADR should include:

- Status: `Proposed`, `Accepted`, `Superseded`, or `Rejected`.
- Context: the current problem and constraints.
- Decision: the direction to follow.
- Consequences: expected benefits, costs, and compatibility concerns.
- Validation: tests, examples, or follow-up work that prove the decision.

## Consequences

- Major refactors should update or add an ADR before broad implementation.
- ADRs do not replace implementation plans. They record durable decisions and
  constraints.
- Existing architecture documents can remain as deep dives and be referenced by
  ADRs instead of duplicated.

## Validation

The first validation step is to keep the engine architecture improvement plan
linked to the ADR index and to add ADRs for FrameScheduler, RenderGraph, RHI,
and runtime asset pipeline boundaries.
