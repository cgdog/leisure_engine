# Project layout and limitations

[Leisure Engine](../Readme.md) · [Project Layout](#project-layout) · [Known Limitations](#known-limitations)

## Project Layout

```text
engine/include/leisure/        Public engine and RHI APIs
engine/include/leisure/animation/ Public animation API
engine/include/leisure/physics/ Public backend-independent physics API
engine/include/leisure/ui/     Public backend-independent ToolUI and OverlayUI APIs
engine/src/                    Engine implementation
engine/src/physics/backend/jolt/ Private Jolt implementation
engine/src/rhi/backend/vulkan/ Vulkan backend
engine/src/ui/                 ToolUI backend and runtime overlay renderer
engine/src/ui/retained/        Runtime widgets, layout, input, documents and paint
engine/shaders/                Slang sources and generated SPIR-V
engine/shaders/post_processing/ Built-in post-process shaders
examples/*/assets/             Example-owned runtime assets and shaders
examples/common/assets/        Runtime assets shared only by examples
examples/                      Validation programs
third_party/                   Vendored dependencies
```

Additional architecture and contributor guidance is documented in `AGENTS.md`.
The current pre-game readiness review is tracked in
`engine/docs/PRE_GAME_ENGINE_REVIEW.md`.

For 3D Gaussian Splatting, see the [implementation overview and Bonsai example](EXAMPLES.md#3d-gaussian-splatting-3dgs),
[current implementation and limits](3DGS_IMPLEMENTATION_ZH.md), and
[original integration plan](3DGS_INTEGRATION_PLAN_ZH.md).

## Known Limitations

- D3D12, Vulkan, and Metal are implemented. Windows/D3D12 is the primary
  development target; Linux and macOS native regression work is deferred to
  later platform passes.
- Jolt is the only implemented physics backend.
- The renderer and resource APIs are still evolving.
- The internal `ToolUI` backends use Dear ImGui with GLFW and the active D3D12,
  Vulkan, or Metal RHI.
- `ToolUI` intentionally exposes a small common widget set rather than every Dear ImGui feature.
- Immediate `OverlayUI` drawing uses per-call sizes. The retained widget tree
  supports hit testing, focus, scrolling and clipping. The HUD has no global
  scale setting.
- Skeletal animation is evaluated on the CPU; skinning itself runs in the vertex shader.
- Compute dispatch is currently exposed through the renderer's material/reflection binding model.
- `PerformanceSnapshot::frame_time_ms` is the EMA-smoothed HUD value;
  `raw_frame_time_ms` is the latest unsmoothed wall-clock delta and is the
  correct input for percentile/outlier reports. Per-pass GPU timestamp queries
  and process/GPU memory snapshots are opt-in through `PerformanceStatsConfig`
  because driver queries can perturb an uncapped workload. D3D12 resolves the
  complete timestamp range once per frame rather than once per query.
- The project-wide CTest suite covers core, asset, RHI, and renderer contracts;
  display-enabled rendering regressions are additionally validated through the examples.
