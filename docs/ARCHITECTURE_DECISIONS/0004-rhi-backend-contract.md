# ADR 0004: RHI Backend Contract

Status: Proposed
Date: 2026-07-03

## Context

The engine currently ships a Vulkan backend and has Metal code in progress.
The public RHI still exposes several Vulkan-shaped concepts, including native
handles and format values that make portability harder to enforce. Renderer
shader loading also still has paths that assume SPIR-V-first artifacts.

Before Metal and future D3D12 work can become reliable, the RHI must define
backend-neutral behavior and an automated conformance suite.

## Decision

Treat RHI as a backend contract rather than a thin Vulkan wrapper.

The contract should move toward:

- Typed RHI handles or interfaces on ordinary render paths instead of raw
  native `void*` values.
- `RHIBackendCapabilities` for format support, bindless/descriptor indexing,
  argument buffers, compute, copy queue, timestamp queries, texture compression,
  and swapchain features.
- A unified bind group model that maps to Vulkan descriptors, Metal argument
  buffers/direct bindings, and future D3D12 descriptor heaps/root signatures.
- `ShaderArtifact` records with source, target, entry point, defines,
  bytecode/source, reflection, and debug metadata.
- Native backend interop isolated behind explicit debug/extension APIs.

## Consequences

- Vulkan may keep implementation-specific paths internally, but public RHI code
  should not require Vulkan concepts.
- Metal work should proceed only against conformance tests that Vulkan also
  passes.
- D3D12 should wait until the common contract is stable enough to avoid
  repeating backend-specific leaks.

## Validation

- Add offscreen RHI conformance tests for buffer upload/readback, texture
  upload/sample, render target, depth, MRT, compute, and descriptor/bind group
  behavior.
- Keep backend capability checks visible in renderer setup and asset import
  format selection.
- Keep shader artifact tests active while removing `.spv` path assumptions.
  The first offline SPIR-V manifest guard now validates checked-in shader
  artifacts; future slices should add per-backend artifacts and reflection
  metadata.
- Use `docs/RHI_CONFORMANCE_TEST_PLAN.md` as the detailed test matrix and
  rollout sequence. The first implementation slice should add capabilities
  queries, buffer readback, and device/capabilities plus buffer upload/readback
  cases before broader render-target and shader tests.
